// The updater's downloads (update/bb_update_http.cpp) against loopback servers: redirects, sizes,
// refusals and stopping.
#include "httplib.h"

#include "../update/bb_update_http.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

namespace {
struct Got {
    std::string data;
    std::size_t limit = 1 << 24, total = 0;
    int asked = 0, stop_after = 0;
};

int take(void* context, const void* data, std::size_t size, std::size_t total) {
    Got& g = *static_cast<Got*>(context);
    if (!data) {
        ++g.asked;
        g.data.clear();
        return g.stop_after == g.asked;
    }
    g.total = total;
    if (size > g.limit - g.data.size()) return 1;
    g.data.append(static_cast<const char*>(data), size);
    return 0;
}
} // namespace

int main() {
    const std::string big(3'000'000, 'x');
    httplib::Server files, site;
    const int file_port = files.bind_to_any_port("127.0.0.1"), port = site.bind_to_any_port("127.0.0.1");
    const std::string file_host = "http://127.0.0.1:" + std::to_string(file_port);
    const std::string host = "http://127.0.0.1:" + std::to_string(port);
    std::string signature, agent;
    files.Get("/file", [&](const httplib::Request& r, httplib::Response& a) {
        signature = r.get_param_value("sig") + " " + r.get_param_value("se");
        a.set_content(big, "application/octet-stream");
    });
    files.Get("/slow", [](const httplib::Request&, httplib::Response& a) {
        a.set_chunked_content_provider("text/plain", [](std::size_t, httplib::DataSink& sink) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            return sink.write("tick", 4);
        });
    });
    site.Get("/latest/download/file", [&](const httplib::Request& r, httplib::Response& a) {
        agent = r.get_header_value("User-Agent");
        a.set_redirect("/download/1/file");
    });
    site.Get("/download/1/file", [&](const httplib::Request&, httplib::Response& a) {
        a.set_redirect(file_host + "/file?sig=a%2Fb%2Bc%3D%3D&se=2026-12-23T22%3A00%3A00Z");
    });
    site.Get("/loop", [](const httplib::Request&, httplib::Response& a) { a.set_redirect("/loop"); });
    std::thread one([&] { files.listen_after_bind(); }), two([&] { site.listen_after_bind(); });
    files.wait_until_ready();
    site.wait_until_ready();

    char error[160];
    Got g;
    assert(bbnet_update_get("bloodborne-ounce/0.2.0", (host + "/latest/download/file").c_str(), take, &g, error,
                            sizeof(error)) == 200);
    assert(g.data == big && g.total == big.size() && g.asked == 3 && agent == "bloodborne-ounce/0.2.0");
    assert(signature == "a/b+c== 2026-12-23T22:00:00Z"); // signed: it means the same on arrival
    g = {};
    assert(bbnet_update_get("x", (host + "/none").c_str(), take, &g, error, sizeof(error)) == 404);
    assert(bbnet_update_get("x", (host + "/loop").c_str(), take, &g, error, sizeof(error)) == 0 && error[0]);
    assert(bbnet_update_get("x", "nonsense", take, &g, error, sizeof(error)) == 0 && error[0]);
    g = {};
    g.limit = 1000; // more than was asked for
    assert(bbnet_update_get("x", (file_host + "/file").c_str(), take, &g, error, sizeof(error)) == 0);
    g = {};
    g.stop_after = 2; // cancelled between two requests
    assert(bbnet_update_get("x", (host + "/latest/download/file").c_str(), take, &g, error, sizeof(error)) == 0 && g.asked == 2);
    // Stopped from another thread, in the middle of a body that never ends.
    bbnet_update_stop();
    g = {};
    const auto start = std::chrono::steady_clock::now();
    std::thread stop([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        bbnet_update_stop();
    });
    assert(bbnet_update_get("x", (file_host + "/slow").c_str(), take, &g, error, sizeof(error)) == 0 && error[0]);
    assert(std::chrono::steady_clock::now() - start < std::chrono::seconds(3) && !g.data.empty());
    stop.join();
    files.stop();
    site.stop();
    one.join();
    two.join();
    assert(bbnet_update_get("x", (host + "/loop").c_str(), take, &g, error, sizeof(error)) == 0 && error[0]); // nobody there
    std::puts("ok");
}
