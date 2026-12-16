#include "ClientVersionNotice.h"
#include <iostream>
#include <stdexcept>

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    using namespace ClientVersionNotice;
    const auto outdated = fromResponse(426, R"({"error":{"code":"client_update_required","minimum_build":500,"message":"Minimum supported build is 500. Update for compatibility."}})");
    require(outdated && outdated->kind == Kind::UpdateRequired, "Minimum client build was not recognized");
    require(outdated->message().find("500") != std::string::npos, "Minimum build missing from notice");
    require(outdated->message().find("Local gameplay") != std::string::npos, "Offline mode missing");
    const auto blocked = fromResponse(426, R"({"error":{"code":"client_version_blacklisted","message":"Blocked for a known issue."}})");
    require(blocked && blocked->kind == Kind::Blacklisted, "Blacklist was not recognized");
    require(blocked->title() != std::string(outdated->title()), "Notices must be distinct");
    require(blocked->message().find("known issue") != std::string::npos, "Server reason missing");
    const auto oldServer = fromResponse(426, R"({"error":{"message":"Minimum supported build is 500. Please update."}})");
    require(oldServer && oldServer->kind == Kind::UpdateRequired, "Legacy minimum-build response not recognized");
    const auto oldBlacklist = fromResponse(426, R"({"error":{"message":"This client version is blocked. Please update the game. Reason: Old policy"}})");
    require(oldBlacklist && oldBlacklist->kind == Kind::Blacklisted, "Legacy blacklist response not recognized");
    require(!fromResponse(426, R"({"error":{"message":"This level requires a newer game version."}})"), "Per-level compatibility triggered a global restriction");
    require(!fromResponse(426, R"({"error":{"code":"other","message":"Minimum supported build is 500."}})"), "Unknown error code was interpreted as a global restriction");
    require(!fromResponse(403, R"({"error":{"code":"client_version_blacklisted"}})"), "Wrong HTTP status was accepted");
    require(!fromResponse(200, R"({"error":{"code":"client_update_required"}})"), "Success triggered a warning");
    require(!fromResponse(426, "not json"), "Malformed response was accepted");
    require(!fromResponse(426, R"({"error":42})"), "Malformed error was accepted");
    std::cout << "Client version notices passed\n";
}
