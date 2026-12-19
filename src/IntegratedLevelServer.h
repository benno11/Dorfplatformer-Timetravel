#pragma once
#include <filesystem>
#include <memory>
#include <string>

namespace IntegratedLevelServer {
struct Response {
    int status=500;
    std::string body;
    std::string contentType="application/json; charset=utf-8";
};
// A single durable guest catalog. The requesting game shares this exact service
// with optional private IPv4 HTTP clients; it never needs a loopback socket.
class Service {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit Service(const std::filesystem::path& directory);
    ~Service();
    Service(const Service&)=delete;
    Service& operator=(const Service&)=delete;
    Response request(const std::string& method,const std::string& target,
                     const std::string& body,const std::string& build);
    // An empty bind stops sharing. LAN availability never controls local access.
    bool share(const std::string& bindUrl);
    bool ready() const;
    std::string status() const;
};
}
