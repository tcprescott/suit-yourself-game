// The game's side of a room. Call poll() once a frame, then take the events.
// Nothing here blocks, and everything runs on the calling thread except the
// address lookup.
#pragma once

#include <memory>
#include <string>

#include "netplay/protocol.h"

namespace netplay {

struct Event {
    enum class Type {
        RoomJoined,    // player = our own ID, text = the room code, or empty after joinListed().
        PlayerJoined,  // player, text = their name. Also sent for those already there.
        PlayerLeft,    // player.
        RoomLocked,    // The match is starting.
        RoomUnlocked,  // The match is over. Others can join again.
        Data,          // player = the sender, data.
        PhoneJoined,   // player = the phone's ID. This and the next two are for the host only.
        PhoneLeft,     // player = the phone's ID.
        PhoneText,     // player = the phone's ID, text.
        Features,      // The server has said what else it can do: see features(). For the host only.
        Returned,      // We are back after comeBack(): player = our own ID, text = the room's code as in RoomJoined. PlayerLeft
                       // and PlayerAway follow for whoever is gone or away.
        PlayerAway,    // player has lost their connection. Their seat waits, and PlayerBack or PlayerLeft follows.
        PlayerBack,    // player.
        WatcherJoined, // player = the watcher's ID, text = their name. For the host only, like the next.
        WatcherLeft,   // player = the watcher's ID.
        WatcherAsks,   // player = the watcher's ID, text = their name. They hear nothing before letWatcherIn.
        WatchCode,     // text = the code for watching. For the host only.
        WaitForHost,   // For a watcher: RoomJoined comes when the host says yes.
        RoomList,      // The public list has arrived or changed: see roomList().
        Listed,        // What became of listRoom(): see listState(). For the host only.
        Closed,        // error; text = details for a log, or nothing. Nothing more will arrive.
    };
    Type type = Type::Closed;
    uint8_t player = 0;
    ErrorCode error = ErrorCode::None;
    uint32_t hostBuild = 0;  // With DifferentGame: whoever has the lower number must update.
    std::string text;
    Bytes data;
};

struct ClientConfig {
    std::string caFile;            // Certificates to trust, for wss addresses.
    int connectTimeoutMs = 5'000;  // For each address of the server.
    int answerTimeoutMs = 15'000;  // From there until we are in the room.
    int pingEveryMs = 20'000;
    int silenceTimeoutMs = 50'000;
    uint8_t features = 0;          // To ask for with a new room, such as kFeatureList | kFeatureWatch.
};

// What a player typed as a server's address, as the client wants it, or nothing if it can't be one. Without ws:// or wss://
// in front, an address of a home network, a bare number or port 24517 means a server without encryption, and any other name
// one with it.
std::string serverAddress(std::string typed);
// The shortest way to type an address that serverAddress() gave.
std::string shortAddress(const std::string& address);
// Whether nobody on the way can read along with this address.
bool isEncrypted(const std::string& address);

class Client {
public:
    explicit Client(ClientConfig config = {});
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    // The server is an address such as wss://example.com or ws://192.168.1.5:24517.
    // A higher build number is a newer game, and everyone in a room must have the
    // same. The answer is a RoomJoined or Closed event. Returns false if the
    // address, name or code can't be right.
    // With a key, 32 random hexadecimal digits, the room waits a while for a host that
    // lost its connection, but only its phones wait with it. The same key and the
    // room's code then ask for that room. The answer can be a room with another code,
    // from an older server, or Closed with NoSuchRoom.
    bool create(const std::string& server, const std::string& name, uint32_t build, uint8_t maxPlayers = kMaxPlayers,
                const std::string& key = {}, const std::string& code = {});
    bool join(const std::string& server, const std::string& code, const std::string& name, uint32_t build);
    // To see and hear what the players send to everyone, also while a match runs. A watcher can't send anything.
    // The RoomJoined event has kEveryone as our own ID.
    bool watch(const std::string& server, const std::string& code, const std::string& name, uint32_t build);
    // Reads the public list of rooms until leave() or another call. A RoomList event comes at once and with each change.
    // An older server closes the connection with BadMessage.
    bool browse(const std::string& server, uint32_t build);
    bool joinListed(const std::string& server, const std::string& id, const std::string& name, uint32_t build);
    void leave();  // No event follows.

    // After Closed: goes back into the room as the same player, or to watch again. The server holds the seat for a while,
    // and one that has restarted makes the room again from what the host says. This needs kFeatureReturn in the
    // configuration and on the server, and players only get back into a locked room. The answer is Returned (for whoever
    // watches: RoomJoined), or Closed again. HostAway means that the host isn't back yet.
    bool canComeBack() const;
    bool comeBack();

    // For the host. Nobody can join a locked room. The board's name is only counted.
    void lockRoom(const std::string& board);
    void unlockRoom();
    void removePlayer(uint8_t player);
    // These two need kFeatureList, or they do nothing and return false. A ban lasts as long as the room, and is for
    // the player's whole network.
    bool banPlayer(uint8_t player);
    bool listRoom(const Listing& listing);  // Also to change what it says.
    bool unlistRoom();
    bool sendToPhone(uint8_t phone, const std::string& text);  // Or kEveryone.
    // With kFeatureCrowd: all of these in one message, of at most kMaxData bytes with 3 more for each and one for each phone.
    bool sendToPhones(const std::vector<PhoneText>& texts);
    // Nobody can watch before this, or if the server lacks kFeatureWatch. With Nobody, those who do are sent away.
    // OwnCode has a code of its own, which arrives as an event; with Ask, each of them waits for letWatcherIn.
    void allowWatchers(Watching who);
    void letWatcherIn(uint8_t watcher);
    void removeWatcher(uint8_t watcher);
    // Arrives as Data from the host.
    bool sendToWatcher(uint8_t watcher, const void* data, size_t size);

    // Messages arrive whole and in order. `to` is a player ID or kEveryone.
    // Only the host can send to one player.
    // Returns false if we aren't in a room, `to` is no player ID, or the message is
    // over kMaxData.
    bool send(uint8_t to, const void* data, size_t size);

    void poll();
    bool nextEvent(Event& out);

    bool isBusy() const;  // Connecting, or in a room.
    bool inRoom() const;
    bool isHost() const;
    bool isWatching() const;
    uint8_t playerId() const;  // kEveryone when not in a room, or watching.
    const std::string& roomCode() const;  // Empty in a room joined from the list.
    // Those we asked for that the server knows too. An older server hangs up on their messages, so ask here first.
    uint8_t features() const;
    const RoomList& roomList() const;
    ListState listState() const;
    size_t queuedBytes() const;  // Waiting to be sent.

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace netplay
