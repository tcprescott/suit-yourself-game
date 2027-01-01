// Invitations: what the game does with a link to a room. The link itself is read by fs_invitation_link.h.
#include "fs_invitation.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>
#include <imgui.h>

#include "fs_game_menu.h"
#include "fs_game_menu_parts.h"
#include "fs_invitation_link.h"
#include "fs_match_lines.h"
#include "fs_mod_memory.h"
#include "fs_online.h"
#include "fs_online_menu.h"
#include "fs_online_room.h"
#include "fs_online_watch.h"
#include "fs_own_screens.h"
#include "fs_party_join.h"
#include "fs_privacy.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace aurora::window {
SDL_Window* get_sdl_window();
}

namespace FsInvitation {
using namespace FsGameMenu;
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kScenes = 0x80817DC4u, kSceneNumber = 0x2A8;

std::mutex g_lock;
std::optional<Link> g_arrived;       // hold g_lock
std::atomic<bool> g_raise{false};

// These belong to the game's thread.
std::optional<Link> g_waits;         // until the player is somewhere where they can be asked
Link g_asked;                        // what the screen is about
bool g_told = false;

enum class Line { None, Menus, Match };
std::atomic<Line> g_line{Line::None};    // for Draw

// ---- the setup program's letter box ----

// installer/app/suit_yourself/links.py writes the file, and takes it as a sign that the game has the link when it is gone.
struct Box {
    std::atomic<bool> stop{false};
    std::thread thread;

    static void Look(const fs::path& file) {
        std::error_code error;
        if (!fs::is_regular_file(file, error)) return;
        const auto age = fs::file_time_type::clock::now() - fs::last_write_time(file, error);
        std::string link(kLongest + 1, '\0');
        {
            std::ifstream in(file, std::ios::binary);
            if (!in) return;
            in.read(link.data(), static_cast<std::streamsize>(link.size()));
            link.resize(static_cast<std::size_t>(in.gcount()));
        }
        fs::remove(file, error);
        if (error) return;    // It is still being written. The next look takes it.
        if (age < std::chrono::minutes(10)) Take(link);    // not one from a start that came to nothing
    }

    void Start() {
        if (thread.joinable()) return;
        thread = std::thread([this, file = RuntimeConfigFile::ApplicationDataDirectory() / "invitation.txt"] {
            while (!stop) {
                Look(file);
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
        });
    }
    ~Box() {
        stop = true;
        if (thread.joinable()) thread.join();
    }
} g_box;

// ---- the question ----

bool Reaches() { return FsOnline::IsOurs() || FsOnline::OnTestServer(); }

void Join() {
    if (!FsPrivacy::Accepted()) {
        Open(FsPrivacy::Question([](bool accepted) { accepted ? Join() : Leave(kMainMenu, false); }));
        return;
    }
    if (g_asked.listed) OnlineRoom::JoinListed(g_asked.room);
    else OnlineRoom::Join(g_asked.room);
    OnlineMenu::OpenLobby(OnlineMenu::Main());
}

void Accept() {
    if (Reaches()) return Join();
    Ask(Words("This room is on our server, but you have\nchosen another one. Change to ours?",
              "Cette salle est sur notre serveur, mais\nvous en avez choisi un autre. Passer au\nnôtre ?",
              "Esta sala está en nuestro servidor, pero\nhas elegido otro. ¿Cambiar al nuestro?"),
        [](bool yes) {
            if (!yes) return;
            FsOnline::Choose(FsOnline::Place::Ours);
            Join();
        });
}

void SayBad(Link::Kind kind, std::function<void()> then) {
    if (kind == Link::Kind::Newer)
        FsOwnScreens::OfferUpdate(Words("This link needs a newer version of\nSuit Yourself.", "Ce lien demande une version plus récente\nde Suit Yourself.", "Este enlace necesita una versión más\nnueva de Suit Yourself."), std::move(then));
    else
        Say(Words("This link doesn't lead to a room. Maybe a\npart of it is missing. Ask for a new one.", "Ce lien ne mène à aucune salle. Il en\nmanque peut-être une partie. Demandez-en\nun autre.",
                  "Este enlace no lleva a ninguna sala.\nQuizá le falta una parte. Pide otro."), std::move(then));
}

const Screen& Question() {
    static Field name{
        .most = 10,
        .take = OnlineMenu::NameLetter,
        .done = [] {
            if (name.text.find_first_not_of(' ') != std::string::npos) OnlineRoom::SetName(name.text);
            name.text = OnlineRoom::Name();
        }};
    static const Screen screen{
        .title = [] {
            return g_asked.kind == Link::Kind::Room ? Words("You're invited to a room", "On vous invite dans une salle", "Te invitan a una sala") : Words("Invitation", "Invitation", "Invitación");
        },
        .buttons = [] {
            std::vector<Button> all;
            if (g_asked.kind == Link::Kind::Room) {
                static std::string last;    // not while it is being typed
                if (OnlineRoom::Name() != last) name.text = last = OnlineRoom::Name();
                all.push_back(Typed(Words("Your name", "Votre nom", "Tu nombre"),
                                    Words("The others see this name in the match.", "Les autres voient ce nom dans la partie.", "Los demás ven este nombre en la partida."), OnlineRoom::Name(), name));
                // Not its code, which viewers of a stream could use.
                all.push_back(Info(Words("Room", "Salle", "Sala"), Words("A link that you opened leads there.", "Un lien que vous avez ouvert y mène.", "Un enlace que has abierto lleva allí."),
                                   g_asked.listed ? Words("Public room", "Salle publique", "Sala pública") : Words("Private room", "Salle privée", "Sala privada")));
                all.push_back({Words("Join", "Rejoindre", "Entrar"), Words("The others will see your name: ", "Les autres verront votre nom : ", "Los demás verán tu nombre: ") + OnlineRoom::Name(), Accept});
            }
            all.push_back({Words("Not now", "Pas maintenant", "Ahora no"), Words("Nobody is told.", "Personne n'en sera informé.", "No se avisa a nadie."), [] { Back(); }});
            return all;
        },
        .each = [] {
            if (g_waits || g_asked.kind == Link::Kind::Room || std::exchange(g_told, true)) return;    // one that waits is taken by OnScreen, right after this
            SayBad(g_asked.kind, [] { Back(); });
        },
        .icon = 3,
        .panel = true,
        .first = kMostRows};
    return screen;
}

void AskNow() {
    g_asked = *std::exchange(g_waits, std::nullopt);
    g_told = false;
}

int Scene() {
    const uint32_t scenes = Memory::Read32(kScenes);
    return scenes == 0 ? 0 : static_cast<int>(Memory::Read32(scenes + kSceneNumber));
}
} // namespace detail
using namespace detail;

void Take(const std::string& text) {
    const Link link = Read(text);
    g_raise = true;
    // What the link said isn't written down: the log can go out with a problem report.
    RT_LOG(RT_TAG_RUNTIME) << "Invitation: " << (link.kind == Link::Kind::Room ? "to a room" : link.kind == Link::Kind::None ? "none, only a start" : "can't be used") << std::endl;
    if (link.kind == Link::Kind::None) return;
    const std::lock_guard lock(g_lock);
    g_arrived = link;
}

std::string LinkTo(const std::string& code) { return FsOnline::IsOurs() && !code.empty() ? For(code) : std::string(); }

void HandleEvent(const SDL_Event& event) {
    // macOS hands links to the program that runs, and SDL passes them on as if they were files dropped on the window.
    if (event.type != SDL_EVENT_DROP_FILE || event.drop.data == nullptr) return;
    const std::string text(event.drop.data);
    if (text.rfind(kScheme, 0) == 0) Take(text);
}

void BetweenFrames() {
    if (!g_raise.exchange(false)) return;
    SDL_Window* const window = aurora::window::get_sdl_window();
    if (window == nullptr) return;
    if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) SDL_RestoreWindow(window);
    SDL_RaiseWindow(window);
}

void EveryFrame() {
    g_box.Start();
    {
        const std::lock_guard lock(g_lock);
        if (g_arrived) g_waits = std::exchange(g_arrived, std::nullopt);
    }
    // The host's own link, or one that was clicked twice.
    if (g_waits && g_waits->kind == Link::Kind::Room && OnlineRoom::Where() == OnlineRoom::State::Open && OnlineRoom::Code() == g_waits->room) g_waits.reset();
    const int scene = Scene();
    const bool menu = scene == static_cast<int>(kMainMenu);
    // The screen asks for its texts and buttons as soon as it is made, which is before OnScreen takes the link.
    static Clock::time_point left;    // the main menu, which then opens the screen: no line for that moment
    if (g_waits && menu) {
        g_asked = *g_waits;
        left = Clock::now();
    }
    const bool opening = Clock::now() - left < std::chrono::seconds(3);
    if (g_waits && menu) OpenFromMainMenu(&Question());
    else OpenFromMainMenu(nullptr);
    // In a match the line goes after a while. In the menus it says where to go. While the game starts, neither is there.
    static Clock::time_point until;
    static bool inMatch = false;    // with this link
    const bool match = g_waits && FsModMemory::InMatch();
    if (match && !std::exchange(inMatch, true)) until = Clock::now() + std::chrono::seconds(12);
    if (!match) inMatch = false;
    g_line = match ? Clock::now() < until ? Line::Match : Line::None : g_waits && !menu && !opening && scene > 0 ? Line::Menus : Line::None;
}

void OnScreen(const Screen& shown) {
    if (!g_waits || parts::g_typing != nullptr || FsPartyJoin::IsOpen()) return;
    if (OnlineRoom::Where() == OnlineRoom::State::None) {
        const bool made = g_asked.kind == g_waits->kind && g_asked.room == g_waits->room;    // the screen, for this link
        AskNow();
        if (&shown != &Question()) Open(Question());
        else if (!made) Refresh();
        return;
    }
    if (shown.lower >= 1000) return;    // A list with details covers the game's message window. Wait until the player leaves it.
    if (g_waits->kind != Link::Kind::Room && &shown != &Question()) return SayBad(std::exchange(g_waits, std::nullopt)->kind, {});    // no reason to leave
    Ask(OnlineRoom::IsHost() ? Words("You have another invitation. Close your\nroom for everyone to answer it?", "Vous avez une autre invitation. Fermer\nvotre salle pour tout le monde et y\nrépondre ?", "Tienes otra invitación. ¿Cerrar tu sala\npara todos y responder?")
                             : Words("You have another invitation. Leave this\nroom to answer it?", "Vous avez une autre invitation. Quitter\ncette salle pour y répondre ?", "Tienes otra invitación. ¿Salir de esta\nsala para responder?"),
        [already = &shown == &Question()](bool yes) {
            if (!yes) {
                g_waits.reset();
                if (already) Back();
                return;
            }
            if (!g_waits) return;
            OnlineWatch::Stop();
            OnlineRoom::Leave();
            AskNow();
            if (already) Refresh();
            else Open(Question());
        });
}

void Draw() {
    const Line line = g_line;
    float width = 0;
    if (line == Line::None || !FsMatchLines::Shown(width)) return;
    const std::string text = line == Line::Match ? Words("You're invited to a room. You can answer in the main menu, after this match.", "On vous invite dans une salle. Répondez dans le menu principal, après cette partie.", "Te invitan a una sala. Responde en el menú principal, después de esta partida.")
                                                 : Words("You're invited to a room. Go to the main menu to answer.", "On vous invite dans une salle. Allez au menu principal pour répondre.", "Te invitan a una sala. Ve al menú principal para responder.");
    FsMatchLines::Draw(*ImGui::GetBackgroundDrawList(), {Words("Invitation", "Invitation", "Invitación"), text}, width / 2, 24, 0.5f, width - 60);
}

} // namespace FsInvitation
