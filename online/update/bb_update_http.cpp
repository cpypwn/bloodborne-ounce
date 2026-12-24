// SPDX-License-Identifier: GPL-3.0-or-later
// The updater's HTTPS client (bb_update_http.h): cpp-httplib over mbedTLS, checked against the same
// root certificates as thd_link.cpp's. GitHub answers with a redirect to its file server.
#include "httplib.h"

#include "bb_update_http.h"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>

#ifdef __SWITCH__
extern "C" const char* bb_online_ca_pem(std::size_t* size);
#endif

#define BBNET_EXPORT extern "C" __attribute__((visibility("default")))

namespace {

std::mutex g_lock;
httplib::Client* g_client; // the request under way, for bbnet_update_stop

struct Current {
    explicit Current(httplib::Client* client) {
        std::lock_guard<std::mutex> guard(g_lock);
        g_client = client;
    }
    ~Current() {
        std::lock_guard<std::mutex> guard(g_lock);
        g_client = nullptr;
    }
};

} // namespace

BBNET_EXPORT int bbnet_update_get(const char* client, const char* url,
                                  int (*take)(void*, const void*, std::size_t, std::size_t), void* context,
                                  char* error, std::size_t error_size) {
    error[0] = 0;
    std::string at = url;
    const bool secure = at.rfind("https://", 0) == 0;
    for (int hop = 0; hop < 5; ++hop) {
        const std::size_t host = at.find("://");
        const std::size_t path = host == std::string::npos ? host : at.find('/', host + 3);
        if (path == std::string::npos || (secure && at.rfind("https://", 0) != 0)) {
            std::snprintf(error, error_size, "unexpected address");
            return 0;
        }
        httplib::Client cli(at.substr(0, path));
        cli.set_follow_location(false);
        cli.set_keep_alive(false);
        cli.set_path_encode(false); // the redirect's is signed as it is
        cli.set_decompress(false);
        // Short, so starting the game never waits long for an answer.
        cli.set_connection_timeout(std::chrono::seconds(5));
        cli.set_read_timeout(std::chrono::seconds(8));
        cli.set_write_timeout(std::chrono::seconds(5));
#ifdef __SWITCH__
        cli.enable_server_certificate_verification(true);
        std::size_t size = 0;
        if (const char* pem = bb_online_ca_pem(&size)) cli.load_ca_cert_store(pem, size);
#endif
        const Current current(&cli);
        if (take(context, nullptr, 0, 0)) return 0;
        std::size_t total = 0;
        const httplib::Headers headers{{"User-Agent", client}, {"Accept-Encoding", "identity"}};
        const httplib::Result res = cli.Get(
            at.substr(path), headers,
            [&](const httplib::Response& r) {
                total = r.get_header_value_u64("Content-Length");
                return true;
            },
            [&](const char* data, std::size_t length) {
                return take(context, data, length, total) == 0;
            });
        if (!res) {
            std::snprintf(error, error_size, "%s", httplib::to_string(res.error()).c_str());
#ifdef CPPHTTPLIB_SSL_ENABLED
            if (res.ssl_backend_error()) {
                const std::size_t used = std::string(error).size();
                std::snprintf(error + used, error_size - used, " (mbedTLS 0x%llx)",
                              static_cast<unsigned long long>(res.ssl_backend_error()));
            }
#endif
            return 0;
        }
        if (res->status < 301 || res->status > 308 || !res->has_header("Location")) return res->status;
        const std::string to = res->get_header_value("Location");
        at = to.rfind('/', 0) == 0 ? at.substr(0, path) + to : to;
    }
    std::snprintf(error, error_size, "too many redirects");
    return 0;
}

BBNET_EXPORT void bbnet_update_stop(void) {
    std::lock_guard<std::mutex> guard(g_lock);
    if (g_client) g_client->stop();
}
