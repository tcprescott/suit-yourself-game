// The parts of HTTP and WebSocket (RFC 6455) that both ends need. Private to the library.
#pragma once

#include <array>
#include <map>
#include <string>

#include "netplay/protocol.h"

namespace netplay::ws {

enum Opcode : uint8_t { Continuation = 0, Text = 1, Binary = 2, Close = 8, Ping = 9, Pong = 10 };

// The first lines of a request or an answer. Header names are in lower case.
struct Head {
    std::string first;
    std::map<std::string, std::string> headers;
    const std::string& get(const std::string& name) const;
};
enum class Result { NeedMore, Ready, Broken };
// Takes the head off the front of `in` once it is complete.
Result takeHead(Bytes& in, Head& out);

std::string newKey();                            // For Sec-WebSocket-Key.
std::string answerTo(const std::string& key);    // For Sec-WebSocket-Accept.
bool contains(const std::string& list, const std::string& word);  // "keep-alive, Upgrade"
std::string escape(const std::string& text);     // Percent encoding.
bool unescape(const std::string& text, std::string& out);

// Only a client masks what it sends.
void append(Bytes& out, Opcode opcode, const void* data, size_t size, bool mask);
void appendClose(Bytes& out, uint16_t code, bool mask);

struct Message {
    Opcode opcode = Binary;
    Bytes data;
};

class Reassembler {
public:
    explicit Reassembler(bool masked) : masked_(masked) {}  // Whether the other side must mask.
    void append(const uint8_t* data, size_t size) { buf_.insert(buf_.end(), data, data + size); }
    Result next(Message& out);

private:
    bool masked_;
    Bytes buf_;
    size_t start_ = 0;
    bool partial_ = false;
    Message whole_;
};

}  // namespace netplay::ws
