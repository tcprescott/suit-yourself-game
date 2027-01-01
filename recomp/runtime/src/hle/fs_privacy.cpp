#include "fs_privacy.h"

#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL_misc.h>
#include <imgui.h>
#include <toml.hpp>

#include "fs_game_menu.h"
#include "fs_online.h"
#include "fs_online_room.h"
#include "fs_online_watch.h"
#include "fs_party.h"
#include "runtime_config.h"

namespace FsPrivacy {
using namespace FsGameMenu;
namespace {

constexpr int kAgreement = 3;    // Goes up when the words say something new. Everyone is then asked again.

enum class State { Open, No, Yes };

std::function<void(bool)> g_then;
bool g_explain = false, g_needed = false;

// [online] agreement is the number of our agreement that was accepted, or 0 for a no. Another server has its own answer:
// agreement_other is the one that was accepted last.
State Read(const std::string& server) {
    try {
        const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
        if (!server.empty()) return toml::find_or(file, "online", "agreement_other", std::string()) == server ? State::Yes : State::Open;
        const int answer = toml::find_or(file, "online", "agreement", -1);
        return answer >= kAgreement ? State::Yes : answer == 0 ? State::No : State::Open;
    } catch (const std::exception&) {
        return State::Open;    // no settings yet, or a broken file, which other code reports
    }
}
// For the server that the game uses now, which can change while it runs.
State& Current() {
    static std::string about = FsOnline::WhichServer();
    static State state = Read(about);
    if (const std::string now = FsOnline::WhichServer(); now != about) {
        about = now;
        state = Read(now);
    }
    return state;
}

bool Ours() { return FsOnline::IsOurs(); }

// The part that isn't about a server, so it is the same with any: fs_update.h.
void ExplainUpdates() {
    Say(Words("Once a day, the game asks GitHub for a new\nversion. GitHub sees your network address.\nTo turn that off, open Help and about in\nthe Suit Yourself menu.",
              "Une fois par jour, le jeu cherche une mise\nà jour sur GitHub, qui voit votre adresse\nréseau. Pour l'arrêter : Aide et à\npropos, dans le menu Suit Yourself.",
              "Una vez al día, el juego busca en GitHub\nuna versión nueva. GitHub ve tu dirección\nde red. Para desactivarlo: Ayuda e\ninformación, en el menú Suit Yourself."));
}

// Only what is true of this version. The policy says the same at more length, and installer/app/suit_yourself/agreement.py
// has it for the setup window.
void Explain() {
    if (FsOnline::Where() == FsOnline::Place::Here)
        return Say(Words("Online play and phones use this computer.\nWhoever joins sees its network address.\nNothing goes over the internet, and\nnothing is kept.",
                         "Le jeu en ligne et les téléphones passent\npar cet ordinateur. Ceux qui se joignent\nvoient son adresse réseau. Rien ne passe\npar Internet et rien n'est gardé.",
                         "El juego en línea y los móviles usan este\nordenador. Quien se une ve su dirección de\nred. Nada pasa por internet y no se guarda\nnada."), ExplainUpdates);
    if (!Ours())
        return Say(Words("Your settings name another server, which\nSuit Yourself's makers don't run. Whoever\nruns it can see what is sent through it,\nand their rules apply.",
                         "Vos réglages indiquent un autre serveur,\nqui n'est pas géré par Suit Yourself. Son\nresponsable peut voir ce qui y passe, et\nses règles s'appliquent.",
                         "Tus ajustes indican otro servidor, que no\nlleva Suit Yourself. Quien lo lleva puede\nver lo que pasa por él, y valen sus\nreglas."), ExplainUpdates);
    Say(Words("Online play and phones use our server.\nIt sees your network address, and passes\nyour name and moves on to the others in\nyour room and whoever the host lets watch.",
              "Le jeu en ligne et les téléphones passent\npar notre serveur. Il voit votre adresse\nréseau et transmet nom et actions à la\nsalle et à ceux que l'hôte laisse regarder.",
              "El juego en línea y los móviles usan\nnuestro servidor. Ve tu dirección de red y\npasa tu nombre y tus jugadas a tu sala y a\nquien el anfitrión deje mirar."),
        [] {
            Say(Words("Names and moves aren't recorded today.\nIf that changes, the game asks you first.\nWe count matches: players and length.\nWhoever runs the server could read along.",
                      "Noms et actions ne sont pas enregistrés\naujourd'hui. Avant tout changement, le jeu\nredemande. Nous comptons les parties. Le\nresponsable pourrait lire ce qui passe.",
                      "Hoy no grabamos nombres ni jugadas. Si\neso cambia, el juego pregunta antes. Solo\ncontamos partidas. Quien lleva el\nservidor podría leer lo que pasa por él."),
                [] {
                    Say(Words("Rooms are private unless the host makes\nthem public. Everyone with the game can\nsee a public room's title, description\nand players' names.",
                              "Une salle est privée, sauf si l'hôte la\nrend publique. Tous ceux qui ont le jeu\nvoient alors son titre, sa description\net les noms des joueurs.",
                              "Una sala es privada si el anfitrión no la\nhace pública. Todos los que tienen el\njuego ven el título, la descripción y los\nnombres de una sala pública."), ExplainUpdates);
                });
        });
}

void Begin() {
    if (!std::exchange(g_needed, false)) return Explain();
    Say(Words("This is an online feature. To use it, you\nneed to accept the online agreement.",
              "C'est une fonction en ligne. Pour\nl'utiliser, il faut accepter l'accord\nen ligne.",
              "Es una función en línea. Para usarla,\ntienes que aceptar el acuerdo en línea."), Explain);
}

void Leave() {
    if (const auto then = std::exchange(g_then, {})) then(Accepted());
}
void Answer(bool accepted) {
    SetAccepted(accepted);
    Leave();
}

} // namespace

bool Accepted() { return Current() == State::Yes; }
bool Answered() { return Current() != State::Open; }

void SetAccepted(bool accepted) {
    const State now = accepted ? State::Yes : State::No;
    if (std::exchange(Current(), now) == now) return;
    if (Ours()) RuntimeConfigFile::WriteSetting("online", "agreement", std::to_string(accepted ? kAgreement : 0));
    else RuntimeConfigFile::WriteSetting("online", "agreement_other", RuntimeConfigFile::FormatString(accepted ? FsOnline::WhichServer() : ""));
    if (accepted) return;
    FsParty::CloseRoom();
    OnlineWatch::Stop();    // which may be waiting to connect again
    if (OnlineRoom::Where() != OnlineRoom::State::None) OnlineRoom::Leave();
}

namespace {
const Screen& Agreement() {
    static const Screen screen{
        .title = [] { return Words("Online agreement", "Accord en ligne", "Acuerdo en línea"); },
        .buttons = [] {
            std::vector<Button> all{
                {Words("Accept", "Accepter", "Aceptar"),
                 Accepted() ? Words("You have accepted it.", "Vous l'avez accepté.", "Ya lo has aceptado.")
                 : Ours()     ? Words("Online play and phones, for people of 13 and older.", "Jeu en ligne et téléphones, à partir de 13 ans.", "Juego en línea y móviles, a partir de 13 años.")
                            : Words("Use online play and phones.", "Utiliser le jeu en ligne et les téléphones.", "Usar el juego en línea y los móviles."),
                 [] { Answer(true); }},
                {Accepted() ? Words("Stop using online services", "Ne plus utiliser les services", "Dejar de usar los servicios")
                            : Words("No thanks", "Non merci", "No, gracias"),
                 Words("Everything else works without it.", "Tout le reste fonctionne sans.", "Todo lo demás funciona sin ello."),
                 [] { Answer(false); }},
                {Words("Read it again", "Relire", "Leer otra vez"),
                 Words("What the server sees and keeps.", "Ce que le serveur voit et garde.", "Lo que el servidor ve y guarda."), Explain}};
            if (Ours())
                all.push_back({Words("Privacy policy", "Confidentialité", "Privacidad"),
                               Words("Opens a page in your browser.", "Ouvre une page dans votre navigateur.", "Abre una página en tu navegador."), OpenPolicy});
            return all;
        },
        .each = [] { if (std::exchange(g_explain, false)) Begin(); },
        .back = Leave};
    return screen;
}
} // namespace

const Screen& Question(std::function<void(bool)> then, bool needed) {
    g_then = std::move(then);
    g_explain = true;
    g_needed = needed;
    return Agreement();
}

void DrawAgreement() {
    if (Ours()) {
        ImGui::TextUnformatted("Online play and phones use our server. It sees your network address, and it passes your name\n"
                               "and your moves on to the others in your room and to anyone the host lets watch. Names and\n"
                               "moves aren't recorded today. If that changes, the game asks you first. We count matches: how\n"
                               "many players and how long. Whoever runs the server could technically read what passes through it.\n"
                               "Everyone with the game can see a public room's title, description and players' names. Rooms are\n"
                               "private unless the host changes that. Online play is for people of 13 and older.");
    } else if (FsOnline::Where() == FsOnline::Place::Here) {
        ImGui::TextUnformatted("Online play and phones use this computer. Whoever joins sees its network address. Nothing goes\n"
                               "over the internet, and nothing is kept.");
    } else {
        ImGui::TextUnformatted("Your settings name another server, which Suit Yourself's makers don't run. Whoever runs it\n"
                               "can see what is sent through it, and their rules apply.");
    }
    ImGui::TextUnformatted("Once a day, the game asks GitHub for a new version. GitHub sees your network address. To turn\n"
                           "that off, open Help > Check for updates.");
    ImGui::Spacing();
    ImGui::TextUnformatted(Accepted() ? "You have accepted this agreement." : "To play online or with phones, you need to accept this agreement. Everything else works without it.");
    if (Accepted()) {
        if (ImGui::Button("Stop using online services")) SetAccepted(false);
    } else if (ImGui::Button("Accept")) {
        SetAccepted(true);
    }
    if (!Ours()) return;
    ImGui::SameLine();
    if (ImGui::Button("Privacy policy")) OpenPolicy();
    ImGui::SameLine();
    if (ImGui::Button("Delete my data")) SDL_OpenURL((FsOnline::OurAddress() + "/privacy#delete").c_str());
}

// Always ours: another server may still have a copy of our page, which wouldn't be true there.
void OpenPolicy() { SDL_OpenURL((FsOnline::OurAddress() + "/privacy").c_str()); }

} // namespace FsPrivacy
