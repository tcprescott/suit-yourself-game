#include "tls.h"

#ifdef NETPLAY_TLS
#include <algorithm>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <psa/crypto.h>

namespace netplay {

struct Tls::Impl {
    net::Socket socket = net::kNone;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config config;
    mbedtls_x509_crt trusted;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context random;
    size_t unfinished = 0;  // After "try again", mbedTLS wants the same amount again.
    bool refused = false;
    int lastError = 0;

    Impl() {
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&config);
        mbedtls_x509_crt_init(&trusted);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&random);
    }
    ~Impl() {
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&trusted);
        mbedtls_ctr_drbg_free(&random);
        mbedtls_entropy_free(&entropy);
    }
    static int onSend(void* self, const unsigned char* data, size_t size) {
        size_t sent = 0;
        const net::Io r = net::transmit(static_cast<Impl*>(self)->socket, data, size, sent);
        return r == net::Io::Done ? static_cast<int>(sent) : r == net::Io::WouldBlock ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_CONN_RESET;
    }
    static int onReceive(void* self, unsigned char* data, size_t size) {
        size_t got = 0;
        const net::Io r = net::receive(static_cast<Impl*>(self)->socket, data, size, got);
        return r == net::Io::Done ? static_cast<int>(got) : r == net::Io::WouldBlock ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_CONN_RESET;
    }
    static net::Io io(int result) {
        return result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE ? net::Io::WouldBlock : net::Io::Closed;
    }
};

Tls::Tls() : impl_(std::make_unique<Impl>()) {}
Tls::~Tls() = default;
bool Tls::available() { return true; }
bool Tls::refused() const { return impl_->refused; }
int Tls::lastError() const { return impl_->lastError; }

bool Tls::start(net::Socket socket, const std::string& host, const std::string& caFile) {
    Impl& t = *impl_;
    t.socket = socket;
    if (psa_crypto_init() != PSA_SUCCESS) return false;
    if (mbedtls_ctr_drbg_seed(&t.random, mbedtls_entropy_func, &t.entropy, nullptr, 0) != 0) return false;
    // A positive answer counts the certificates that it couldn't read.
    if (mbedtls_x509_crt_parse_file(&t.trusted, caFile.c_str()) < 0 || t.trusted.version == 0) return false;
    if (mbedtls_ssl_config_defaults(&t.config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) != 0) return false;
    mbedtls_ssl_conf_authmode(&t.config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&t.config, &t.trusted, nullptr);
    mbedtls_ssl_conf_rng(&t.config, mbedtls_ctr_drbg_random, &t.random);
    if (mbedtls_ssl_setup(&t.ssl, &t.config) != 0 || mbedtls_ssl_set_hostname(&t.ssl, host.c_str()) != 0) return false;
    mbedtls_ssl_set_bio(&t.ssl, &t, Impl::onSend, Impl::onReceive, nullptr);
    return true;
}

net::Io Tls::handshake() {
    const int r = mbedtls_ssl_handshake(&impl_->ssl);
    if (r == 0) return net::Io::Done;
    impl_->refused = r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
    return Impl::io(r);
}

net::Io Tls::receive(uint8_t* buffer, size_t size, size_t& got) {
    // A server may send tickets for later connections, but not so many that they hold up the game.
    for (int tickets = 0; tickets < 16; ++tickets) {
        const int r = mbedtls_ssl_read(&impl_->ssl, buffer, size);
        if (r > 0) { got = static_cast<size_t>(r); return net::Io::Done; }
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
#endif
        impl_->lastError = r;
        return r == 0 ? net::Io::Closed : Impl::io(r);
    }
    return net::Io::WouldBlock;
}

net::Io Tls::transmit(const uint8_t* data, size_t size, size_t& sent) {
    const size_t amount = impl_->unfinished ? impl_->unfinished : std::min<size_t>(size, 8 * 1024);
    const int r = mbedtls_ssl_write(&impl_->ssl, data, amount);
    if (r >= 0) { impl_->unfinished = 0; sent = static_cast<size_t>(r); return net::Io::Done; }
    const net::Io io = Impl::io(r);
    impl_->unfinished = io == net::Io::WouldBlock ? amount : 0;
    return io;
}

}  // namespace netplay
#else
namespace netplay {
struct Tls::Impl {};
Tls::Tls() = default;
Tls::~Tls() = default;
bool Tls::available() { return false; }
bool Tls::start(net::Socket, const std::string&, const std::string&) { return false; }
bool Tls::refused() const { return false; }
int Tls::lastError() const { return 0; }
net::Io Tls::handshake() { return net::Io::Closed; }
net::Io Tls::receive(uint8_t*, size_t, size_t&) { return net::Io::Closed; }
net::Io Tls::transmit(const uint8_t*, size_t, size_t&) { return net::Io::Closed; }
}  // namespace netplay
#endif
