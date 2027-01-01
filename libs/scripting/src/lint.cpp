#include "scripting/lint.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <utility>

#include "Luau/Ast.h"
#include "Luau/Parser.h"

#include "scripting/host.h"

namespace scripting {
namespace {

using namespace Luau;

constexpr std::size_t kSyntaxMistakes = 3;  // more of them mostly follow from the first
constexpr std::size_t kFindings = 100;
constexpr int kLookups = 40;                // names to look up in the sandbox for one script

int distance(const std::string& a, const std::string& b) {
    std::vector<int> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) row[j] = static_cast<int>(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        int corner = std::exchange(row[0], static_cast<int>(i));
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const int change = corner + (a[i - 1] != b[j - 1]);
            corner = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, change});
        }
    }
    return row[b.size()];
}

bool has(const std::vector<std::string>& all, const std::string& name) { return std::find(all.begin(), all.end(), name) != all.end(); }

std::string quoted(const std::string& name) { return "'" + (name.size() > 40 ? name.substr(0, 40) + "..." : name) + "'"; }

std::string meant(const std::string& name, const std::vector<std::string>& names) {
    const std::string found = closest(name, names);
    return found.empty() ? "" : " Did you mean " + quoted(found) + "?";
}

// Whether the sandbox has this, such as "print" or "math.floor". Asks a sandbox, so that there is no list to keep.
bool inSandbox(const std::string& name) {
    struct NoGame : GameView {
        bool playerField(int, const std::string&, Field*) override { return false; }
    } game;
    return Host(game, {}).check("lookup", "assert(" + name + " ~= nil)").empty();
}

enum class Kind { Unknown, Player, Square, Memory, Game, Players, Squares, Owner, SquareType };

AstExpr* plain(AstExpr* e) {
    while (auto* group = e->as<AstExprGroup>()) e = group->expr;
    return e;
}

bool isGlobal(AstExpr* e, const char* name) {
    auto* global = plain(e)->as<AstExprGlobal>();
    return global && global->name == name;
}

// "table.insert" for a call of that, "" for anything else than a global or a field of one.
std::string calledName(AstExprCall* call) {
    AstExpr* func = plain(call->func);
    if (auto* global = func->as<AstExprGlobal>()) return global->name.value;
    if (auto* index = func->as<AstExprIndexName>())
        if (auto* global = plain(index->expr)->as<AstExprGlobal>()) return std::string(global->name.value) + "." + index->index.value;
    return "";
}

// The variable that x, x.y or x[1].z belongs to.
AstExpr* rootOf(AstExpr* e) {
    for (;;) {
        e = plain(e);
        if (auto* name = e->as<AstExprIndexName>()) e = name->expr;
        else if (auto* index = e->as<AstExprIndexExpr>()) e = index->expr;
        else return e;
    }
}

// What game.card's play is given, as if it were an event.
const Offer::Event kPlay{"a card's play", {"player", "card"}, false, true, true};

struct Handler {
    const Offer::Event* event;
    AstExprFunction* function;
};

// First pass: which variables ever change, which hold functions, and the handlers.
struct Collect : AstVisitor {
    using AstVisitor::visit;
    explicit Collect(const Offer& offer, Lint& out) : offer(offer), out(out) {}
    const Offer& offer;
    Lint& out;
    std::set<const AstLocal*> changed;
    std::set<std::string> globals;
    std::map<const AstLocal*, AstExprFunction*> functions;
    std::vector<Handler> handlers;

    void change(AstExpr* var) {
        if (auto* local = plain(var)->as<AstExprLocal>()) changed.insert(local->local);
        else if (auto* global = plain(var)->as<AstExprGlobal>()) globals.insert(global->name.value);
    }
    bool visit(AstStatAssign* s) override {
        for (AstExpr* var : s->vars) change(var);
        return true;
    }
    bool visit(AstStatCompoundAssign* s) override { return change(s->var), true; }
    bool visit(AstStatFunction* s) override { return change(s->name), true; }
    bool visit(AstStatLocalFunction* s) override { return functions[s->name] = s->func, true; }
    bool visit(AstStatLocal* s) override {
        for (std::size_t i = 0; i < s->vars.size && i < s->values.size; ++i)
            if (auto* function = plain(s->values.data[i])->as<AstExprFunction>()) functions[s->vars.data[i]] = function;
        return true;
    }
    AstExprFunction* functionIn(AstExpr* e) const {
        e = plain(e);
        if (auto* local = e->as<AstExprLocal>())
            if (const auto known = functions.find(local->local); known != functions.end()) return known->second;
        return e->as<AstExprFunction>();
    }
    bool visit(AstExprCall* call) override {
        if (calledName(call) == "game.card" && call->args.size == 2) {
            auto* card = plain(call->args.data[1])->as<AstExprTable>();
            for (std::size_t i = 0; card && i < card->items.size; ++i) {
                auto* key = card->items.data[i].key ? card->items.data[i].key->as<AstExprConstantString>() : nullptr;
                if (!key || std::string(key->value.data, key->value.size) != "play") continue;
                if (auto* function = functionIn(card->items.data[i].value)) handlers.push_back({&kPlay, function});
            }
            return true;
        }
        if (calledName(call) != "game.on" || call->args.size < 2) return true;
        auto* name = plain(call->args.data[0])->as<AstExprConstantString>();
        if (!name) return true;
        const std::string event(name->value.data, name->value.size);
        const auto found = std::find_if(offer.events.begin(), offer.events.end(), [&](const auto& each) { return each.name == event; });
        if (found == offer.events.end()) return true;    // loading refuses it
        out.handlers.emplace(event, static_cast<int>(call->location.begin.line) + 1);
        if (auto* function = functionIn(call->args.data[1])) handlers.push_back({&*found, function});
        return true;
    }
};

struct Reader : AstVisitor {
    using AstVisitor::visit;
    Reader(const Offer& offer, Lint& out, const Collect& known) : offer(offer), out(out), known(known) {}
    const Offer& offer;
    Lint& out;
    const Collect& known;
    std::map<const AstLocal*, Kind> kinds;
    std::map<std::string, bool> looked;

    void hint(const Location& where, std::string words) {
        if (out.findings.size() < kFindings) out.findings.push_back({static_cast<int>(where.begin.line) + 1, false, std::move(words)});
    }

    Kind kindOf(AstExpr* e) const {
        e = plain(e);
        if (auto* local = e->as<AstExprLocal>()) {
            const auto found = kinds.find(local->local);
            return found == kinds.end() ? Kind::Unknown : found->second;
        }
        if (isGlobal(e, "game")) return Kind::Game;
        if (auto* index = e->as<AstExprIndexExpr>()) {
            const Kind of = kindOf(index->expr);
            return of == Kind::Players ? Kind::Player : of == Kind::Squares ? Kind::Square : Kind::Unknown;
        }
        auto* field = e->as<AstExprIndexName>();
        if (!field) return Kind::Unknown;
        const Kind of = kindOf(field->expr);
        const AstName name = field->index;
        if (of == Kind::Player) return name == "square" ? Kind::Square : name == "memory" ? Kind::Memory : Kind::Unknown;
        if (of == Kind::Square) return name == "owner" ? Kind::Owner : name == "type" ? Kind::SquareType : Kind::Unknown;
        if (of == Kind::Game)
            return name == "current_player" ? Kind::Player : name == "players" ? Kind::Players : name == "squares" ? Kind::Squares
                 : name == "memory" ? Kind::Memory : Kind::Unknown;
        return Kind::Unknown;
    }
    void setKind(const AstLocal* local, Kind kind) {
        if (kind != Kind::Unknown && !known.changed.count(local)) kinds[local] = kind;
    }

    bool visit(AstStatLocal* s) override {
        for (std::size_t i = 0; i < s->vars.size && i < s->values.size; ++i) setKind(s->vars.data[i], kindOf(s->values.data[i]));
        return true;
    }
    bool visit(AstStatForIn* s) override {
        if (s->values.size == 0 || s->vars.size < 2) return true;
        AstExpr* list = plain(s->values.data[0]);
        if (auto* call = list->as<AstExprCall>())
            if (const std::string name = calledName(call); (name == "ipairs" || name == "pairs") && call->args.size == 1) list = call->args.data[0];
        const Kind kind = kindOf(list);
        if (kind == Kind::Players) setKind(s->vars.data[1], Kind::Player);
        if (kind == Kind::Squares) setKind(s->vars.data[1], Kind::Square);
        return true;
    }

    void noField(AstExprIndexName* e, const char* what, const std::vector<std::string>& fields, std::vector<std::string> more) {
        const std::string name = e->index.value;
        if (e->index == kParseNameError || has(fields, name) || has(more, name)) return;
        more.insert(more.end(), fields.begin(), fields.end());
        hint(e->indexLocation, std::string(what) + " has no " + quoted(name) + "." + meant(name, more));
    }
    bool visit(AstExprIndexName* e) override {
        const Kind of = kindOf(e->expr);
        if (of == Kind::Player) noField(e, "A player", offer.playerFields, {"memory"});
        else if (of == Kind::Square) noField(e, "A square", offer.squareFields, {});
        else if (of == Kind::Game) noField(e, "game", offer.matchFields, {"on", "random", "memory", "pay", "give", "card", "ask", "give_card", "team_vote"});
        else if (auto* global = plain(e->expr)->as<AstExprGlobal>(); global && !known.globals.count(global->name.value)) {
            const std::string library = global->name.value, name = library + "." + e->index.value;
            if (name == "math.random" || name == "math.randomseed") hint(e->location, "Mods can't use " + name + ", because online every computer would get other numbers. Use game.random.");
            else if (exists(library) && !exists(name)) hint(e->location, "There is no " + quoted(name) + ".");
        }
        return true;
    }
    bool visit(AstExprIndexExpr* e) override {
        const auto* index = plain(e->index)->as<AstExprIndexName>();
        if (kindOf(e->expr) == Kind::Players && index && (index->index == "owner" || index->index == "index"))
            hint(e->location, "game.players only has who is still in the match, so number 3 in it isn't always player 3. Go through the list and compare index.");
        return true;
    }
    bool exists(const std::string& name) {
        if (const auto found = looked.find(name); found != looked.end()) return found->second;
        if (looked.size() >= kLookups) return true;
        return looked[name] = inSandbox(name);
    }
    bool visit(AstExprGlobal* e) override {
        const std::string name = e->name.value;
        if (e->name == kParseNameError || name == "game" || known.globals.count(name) || exists(name)) return true;
        if (name == "player" || name == "square") hint(e->location, "There is no " + quoted(name) + " here. A handler gets it as an argument: function(" + name + ", ...).");
        else if (name == "os" || name == "io" || name == "require" || name == "loadstring" || name == "debug") hint(e->location, "Mods can't use " + quoted(name) + ".");
        else hint(e->location, "Nothing here is called " + quoted(name) + ", so it is nil." + meant(name, {"game", "math", "string", "table", "print", "ipairs", "pairs", "tostring", "tonumber", "assert"}));
        return true;
    }

    bool visit(AstExprBinary* e) override {
        if (e->op != AstExprBinary::CompareEq && e->op != AstExprBinary::CompareNe) return true;
        for (auto [one, other] : {std::pair(e->left, e->right), std::pair(e->right, e->left)}) {
            const Kind kind = kindOf(one);
            const bool number = plain(other)->is<AstExprConstantNumber>();
            auto* text = plain(other)->as<AstExprConstantString>();
            if (kind == Kind::Player && (number || text || kindOf(other) == Kind::Owner))
                hint(e->location, std::string("This compares a player with a ") + (text ? "text" : "number") + ", which are never the same. Use the player's index.");
            else if (kind == Kind::Square && (number || text))
                hint(e->location, std::string("This compares a square with a ") + (text ? "text, which are never the same. Use its type." : "number, which are never the same. Use its index."));
            else if (kind == Kind::SquareType && text) {
                const std::string type(text->value.data, text->value.size);
                if (!has(offer.squareTypes, type)) hint(text->location, "No square has the type " + quoted(type) + "." + meant(type, offer.squareTypes));
            }
        }
        return true;
    }

    void written(AstExpr* var) {
        auto* field = plain(var)->as<AstExprIndexName>();
        if (!field) return;
        const Kind of = kindOf(field->expr);
        if (of == Kind::Player || of == Kind::Square)
            hint(var->location, "A mod can't change this directly. It answers events with 'return', and keeps numbers of its own in memory.");
    }
    bool visit(AstStatAssign* s) override {
        for (AstExpr* var : s->vars) written(var);
        return true;
    }
    bool visit(AstStatCompoundAssign* s) override { return written(s->var), true; }
};

// What one handler does.
struct HandlerReader : AstVisitor {
    using AstVisitor::visit;
    HandlerReader(Reader& reader, const Handler& handler) : reader(reader), handler(handler) {}
    Reader& reader;
    const Handler& handler;
    bool answers = false, acts = false, setsAnswer = false;
    std::size_t inner = handler.function->functionDepth;     // where the handler's own variables are
    std::set<std::string> outside;

    void written(AstExpr* var, const Location& where) {
        AstExpr* root = rootOf(var);
        if (auto* field = plain(var)->as<AstExprIndexName>(); field && reader.kindOf(field->expr) == Kind::Memory) {
            acts = true;
            if (!handler.event->remembers) reader.hint(where, "Memory can't be changed in " + handler.event->name + ", only in " + onlyIn() + ".");
            return;
        }
        std::string name;
        if (auto* local = root->as<AstExprLocal>()) {
            const auto& arguments = handler.function->args;
            if (root == plain(var) && arguments.size > 0 && arguments.size == handler.event->arguments.size() && local->local == arguments.data[arguments.size - 1]) setsAnswer = true;
            if (local->local->functionDepth >= inner || isArgument(local->local)) return;
            name = local->local->name.value;
        } else if (auto* global = root->as<AstExprGlobal>(); global && !(global->name == "game")) {
            name = global->name.value;
        }
        if (name.empty()) return;
        acts = true;
        if (!handler.event->inMatch || !outside.insert(name).second) return;
        reader.hint(where, quoted(name) + " is kept outside the handler. The game can ask several times, and an online match can get out of step. Keep such numbers in game.memory.");
    }
    std::string onlyIn() const {
        std::string events;
        for (const auto& each : reader.offer.events)
            if (each.remembers) events += (events.empty() ? "" : ", ") + each.name;
        return events + " and a card's play";
    }
    bool isArgument(const AstLocal* local) const {
        return std::find(handler.function->args.begin(), handler.function->args.end(), local) != handler.function->args.end();
    }

    bool visit(AstExprFunction*) override { return true; }
    bool visit(AstStatReturn* s) override {
        if (s->list.size > 0) answers = true;    // also one of a function in it: rather say too little
        return true;
    }
    bool visit(AstStatAssign* s) override {
        for (AstExpr* var : s->vars) written(var, s->location);
        return true;
    }
    bool visit(AstStatCompoundAssign* s) override { return written(s->var, s->location), true; }
    bool visit(AstExprCall* call) override {
        const std::string name = calledName(call);
        if ((name == "game.pay" || name == "game.give" || name == "game.ask" || name == "game.give_card") && !handler.event->remembers)
            reader.hint(call->location, name + " can't be used in " + handler.event->name + ", only in " + onlyIn() + ".");
        if ((name == "table.insert" || name == "table.remove" || name == "table.clear" || name == "table.sort") && call->args.size > 0) written(call->args.data[0], call->location);
        else if (name.compare(0, 5, "math.") != 0 && name.compare(0, 7, "string.") != 0 && name != "game.random" && name != "tostring" && name != "tonumber" && name != "type") acts = true;
        return true;
    }
};

void readHandler(Reader& reader, const Handler& handler) {
    const auto& given = handler.event->arguments;
    const auto& taken = handler.function->args;
    std::string order;
    for (const auto& each : given) order += (order.empty() ? "" : ", ") + each;
    const std::string takes = handler.event->name + " gives (" + order + ")";
    for (std::size_t i = 0; i < taken.size; ++i) {
        const std::string name = taken.data[i]->name.value;
        const auto at = std::find(given.begin(), given.end(), name);
        if (at != given.end() && static_cast<std::size_t>(at - given.begin()) != i) {
            reader.hint(taken.data[i]->location, takes + " in this order, so " + quoted(name) + " is something else here.");
            break;
        }
        if (i >= given.size()) {
            reader.hint(taken.data[i]->location, takes + ", so " + quoted(name) + " is always nil.");
            break;
        }
    }
    HandlerReader inside(reader, handler);
    handler.function->body->visit(&inside);
    if (!handler.event->answers || inside.answers) return;
    if (inside.setsAnswer) reader.hint(handler.function->location, "This changes " + quoted(given.back()) + ", but never answers. Add 'return " + given.back() + "' at the end.");
    else if (!inside.acts) reader.hint(handler.function->location, "This handler never answers, so it changes nothing. Use 'return' with the new " + quoted(given.back()) + ".");
}

} // namespace

std::string closest(const std::string& name, const std::vector<std::string>& names) {
    if (name.empty() || name.size() > 40) return "";
    std::string lower = name, best;
    for (char& c : lower) c = c == ' ' || c == '-' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    int least = name.size() <= 4 ? 2 : 3;
    for (const auto& each : names)
        if (const int d = distance(lower, each); d < least) least = d, best = each;
    return best;
}

Lint lint(const std::string& source, const Offer& offer) {
    Lint out;
    Allocator allocator;
    AstNameTable names(allocator);
    const std::size_t mark = source.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    const ParseResult parsed = Parser::parse(source.data() + mark, source.size() - mark, names, allocator);
    std::set<int> lines;
    for (const auto& error : parsed.errors) {
        const int line = static_cast<int>(error.getLocation().begin.line) + 1;
        if (out.findings.size() < kSyntaxMistakes && lines.insert(line).second) out.findings.push_back({line, true, error.getMessage()});
    }
    if (!parsed.errors.empty() || !parsed.root) return out;
    out.empty = parsed.root->body.size == 0;

    Collect known(offer, out);
    parsed.root->visit(&known);
    Reader reader(offer, out, known);
    for (const auto& handler : known.handlers)
        for (std::size_t i = 0; i < handler.function->args.size && i < handler.event->arguments.size(); ++i) {
            const std::string& name = handler.event->arguments[i];
            reader.setKind(handler.function->args.data[i], name == "player" ? Kind::Player : name == "square" ? Kind::Square : Kind::Unknown);
        }
    parsed.root->visit(&reader);
    for (const auto& handler : known.handlers) readHandler(reader, handler);

    std::stable_sort(out.findings.begin(), out.findings.end(), [](const auto& a, const auto& b) { return a.line < b.line; });
    out.findings.erase(std::unique(out.findings.begin(), out.findings.end(), [](const auto& a, const auto& b) { return a.line == b.line && a.words == b.words; }), out.findings.end());
    return out;
}

} // namespace scripting
