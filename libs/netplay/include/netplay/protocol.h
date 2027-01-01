// The messages that the client and the room server exchange. See docs/PROTOCOL.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace netplay {

using Bytes = std::vector<uint8_t>;

constexpr uint16_t kProtocolVersion = 2;
constexpr uint16_t kDefaultPort = 24517;
constexpr size_t kMaxPlayers = 4;
constexpr size_t kMaxData = 64 * 1024;  // The game's largest message is about 12 KB.
constexpr size_t kMaxMessage = kMaxData + 16;
constexpr size_t kMaxName = 32;  // Bytes of UTF-8.
constexpr size_t kCodeLength = 6;
constexpr uint8_t kHostId = 0;
constexpr uint8_t kEveryone = 0xFF;
constexpr size_t kMaxPhones = 250;    // In a room with kFeatureCrowd.
constexpr size_t kFewPhones = 8;      // In any other.
constexpr size_t kMaxFromPhone = 2 * 1024;
constexpr size_t kMaxToPhone = 16 * 1024;
constexpr size_t kMaxWatchers = 8;
constexpr size_t kMaxBoardName = 64;  // Bytes of UTF-8.
constexpr size_t kMaxTitle = 64, kMaxDescription = 160;
constexpr size_t kMaxListedRooms = 100;
constexpr size_t kListIdLength = 12;

enum class Msg : uint8_t {
    // From the host only.
    LockRoom = 4,    // The match starts.
    UnlockRoom = 5,  // The match is over, and others can join again.
    RemovePlayer = 6,
    ToPhone = 7,
    ListRoom = 8,    // Or take it off the list.
    BanPlayer = 9,   // Remove a player, who can't come back.
    AllowWatchers = 10,
    RemoveWatcher = 11,
    ToWatcher = 12,
    ToPhones = 13,
    LetWatcherIn = 15,
    // Both ways.
    Data = 16,
    // To a player.
    RoomJoined = 33,
    PlayerJoined = 34,
    PlayerLeft = 35,
    RoomLocked = 36,
    RoomUnlocked = 37,
    Error = 38,  // Always the last message.
    PhoneJoined = 39,
    PhoneLeft = 40,
    FromPhone = 41,
    Features = 42,
    RoomList = 43,
    Listed = 44,
    WatcherJoined = 45,
    WatcherLeft = 46,
    WatchCode = 49,
    WaitForHost = 50,
    WatcherAsks = 51,
    Returned = 52,    // In place of RoomJoined, to a player who has come back.
    PlayerAway = 53,  // Lost their connection. Their seat waits for them.
    PlayerBack = 54,
    RoomId = 55,      // With it a guest or a watcher can come back.
    SeatKey = 56,     // To the host: by what a guest is known when the server has forgotten the room.
};

// What a server can do beyond the first version 2. A bit for each.
constexpr uint8_t kFeatureList = 1;   // The public list of rooms.
// Who may watch, as in AllowWatchers.
enum class Watching : uint8_t { Nobody, RoomCode, OwnCode, Ask };

constexpr uint8_t kFeatureWatch = 2;  // Watching a match.
constexpr uint8_t kFeatureReturn = 4;  // Players can come back into a running match, also after the server has restarted.
constexpr uint8_t kFeatureCrowd = 8;   // Hundreds of phones in the room, and ToPhones.
constexpr uint8_t kServerFeatures = kFeatureList | kFeatureWatch | kFeatureReturn | kFeatureCrowd;  // Of the server in this library.

enum class ErrorCode : uint8_t {
    None = 0,
    BadMessage = 1,
    WrongVersion = 2,
    NoSuchRoom = 3,
    RoomFull = 4,
    RoomIsLocked = 5,
    DifferentGame = 6,  // Another build than the host's.
    ServerFull = 7,
    TooManyTries = 8,
    TooMuchData = 9,
    TimedOut = 10,
    HostLeft = 11,
    Removed = 12,  // By the host.
    HostAway = 13,  // The host lost its connection. Phones can join again and wait for it, and others can try again.
    NotListed = 14,
    NoWatchers = 16,  // The host lets nobody watch.
    SeatGone = 17,    // The match goes on without this player, who was away for too long.
    // Raised by the client itself.
    CannotConnect = 100,
    ConnectionLost = 101,
    NotSecure = 102,  // The server couldn't prove who it is.
};

const char* describe(ErrorCode code);

// The secret by which a host gets its room back: 32 digits of 0-9 and a-f.
bool isRoomKey(const std::string& key);
std::string newRoomKey();
// What others may know of a key: its hash, as 64 of the same digits. The host's is the room's ID.
std::string idOf(const std::string& key);
bool isRoomId(const std::string& id);

// Upper-cases a typed room code and drops spaces and dashes.
std::string normalizeCode(const std::string& typed);
extern const char kCodeAlphabet[];
bool isCode(const std::string& text);  // As normalizeCode writes it.

bool isValidName(const std::string& name, size_t most = kMaxName);
bool isValidText(const std::string& text);  // UTF-8.

// ---- The public list of rooms ----

enum class BoardKind : uint8_t { Undecided = 0, Original = 1, Custom = 2 };

// What a host says about its room.
struct Listing {
    std::string title, description;  // Shown to strangers. The title can't be empty.
    BoardKind boardKind = BoardKind::Undecided;
    std::string board;    // Its name, or empty.
    uint8_t mods = 0;     // How many are on.
    uint16_t seconds = 0;  // For a decision, or 0 for no limit.
    bool operator==(const Listing& o) const {
        return title == o.title && description == o.description && boardKind == o.boardKind && board == o.board && mods == o.mods && seconds == o.seconds;
    }
};
bool isValidListing(const Listing& listing);

struct ListedRoom : Listing {
    std::string id;      // For Client::joinListed. It isn't the room's code.
    uint8_t flags = 0;   // Always 0 for now.
    uint8_t maxPlayers = 0;
    uint16_t minutes = 0;  // Since it was listed.
    std::vector<std::string> players;  // The host first.
};
struct RoomList {
    uint8_t olderGames = 0, newerGames = 0;  // Rooms that only another version of the game can join.
    std::vector<ListedRoom> rooms;           // Newest first.
};

// What became of a host's wish to have its room in the list. A listed room that is full or in a match isn't shown.
enum class ListState : uint8_t { Off = 0, On = 1, ListFull = 2, TooManyRooms = 3, BadWords = 4 };

// A text for some phones. Many of these travel in one message.
struct PhoneText {
    std::vector<uint8_t> phones;
    std::string text;
};

class Writer {
public:
    explicit Writer(Msg type);
    Writer& u8(uint8_t v);
    Writer& u16(uint16_t v);
    Writer& u32(uint32_t v);
    Writer& str(const std::string& s);  // At most 255 bytes.
    Writer& raw(const void* data, size_t size);
    Bytes finish() { return std::move(out_); }

private:
    Bytes out_;
};

// Reads a message body. After any read past the end, ok() is false.
class Reader {
public:
    Reader(const uint8_t* data, size_t size) : p_(data), left_(size) {}
    uint8_t u8();
    uint16_t u16();
    uint32_t u32();
    std::string str();
    void raw(void* out, size_t size);
    Bytes rest();
    bool ok() const { return ok_; }
    bool done() const { return ok_ && left_ == 0; }

private:
    bool take(size_t size);
    const uint8_t* p_;
    size_t left_;
    bool ok_ = true;
};

}  // namespace netplay
