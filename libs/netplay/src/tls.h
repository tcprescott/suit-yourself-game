// Encryption for wss addresses, with mbedTLS. Private to the library.
#pragma once

#include <memory>
#include <string>

#include "socket.h"

namespace netplay {

class Tls {
public:
    Tls();
    ~Tls();
    static bool available();
    // The file holds the certificates to trust, as PEM.
    bool start(net::Socket socket, const std::string& host, const std::string& caFile);
    net::Io handshake();  // Closed means that the server couldn't be trusted, or hung up.
    bool refused() const;  // The certificate was the reason.
    net::Io receive(uint8_t* buffer, size_t size, size_t& got);
    int lastError() const;  // The number from mbedTLS for why the last receive ended the connection.
    net::Io transmit(const uint8_t* data, size_t size, size_t& sent);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace netplay
