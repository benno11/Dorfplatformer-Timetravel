#pragma once

#include <optional>
#include <string>
#include <utility>
#include <nlohmann/json.hpp>

namespace ClientVersionNotice {
enum class Kind { UpdateRequired, Blacklisted };

struct Notice {
    Kind kind;
    std::string detail;

    const char* title() const {
        return kind == Kind::Blacklisted ? "Game version blacklisted" : "Game update required";
    }

    std::string message() const {
        std::string result = kind == Kind::Blacklisted
            ? "The server has blacklisted this build of Dorfplatformer Timetravel."
            : "Your version of Dorfplatformer Timetravel is too old for this server.";
        if (!detail.empty()) result += "\n\n" + detail;
        result += "\n\nUpdate to a supported version to regain access to the server. "
                  "Local gameplay and update downloads remain available.";
        return result;
    }
};

// A per-level 426 is not a global client restriction. Only the server's
// explicit policy codes, or the exact legacy policy message prefixes, qualify.
inline std::optional<Notice> fromResponse(long status, const std::string& body) {
    if (status != 426 || body.empty() || body.size() > 64 * 1024) return std::nullopt;
    const auto json = nlohmann::json::parse(body, nullptr, false);
    if (!json.is_object()) return std::nullopt;
    const auto error = json.find("error");
    if (error == json.end() || !error->is_object()) return std::nullopt;
    const auto message = error->find("message");
    std::string detail = message != error->end() && message->is_string()
        ? message->get<std::string>() : std::string{};
    const auto code = error->find("code");
    Kind kind;
    if (code != error->end()) {
        if (*code == "client_update_required") kind = Kind::UpdateRequired;
        else if (*code == "client_version_blacklisted") kind = Kind::Blacklisted;
        else return std::nullopt;
    } else if (detail.rfind("Minimum supported build is ", 0) == 0) {
        kind = Kind::UpdateRequired;
    } else if (detail.rfind("This client version is blocked. Please update the game. Reason: ", 0) == 0) {
        kind = Kind::Blacklisted;
    } else {
        return std::nullopt;
    }
    // Remove embedded control characters, keep UTF-8 intact, and cap notices.
    for (char& c : detail) {
        if (static_cast<unsigned char>(c) < 32 && c != '\n' && c != '\t') c = ' ';
    }
    if (detail.size() > 4096) {
        size_t length = 4096;
        while (length && (static_cast<unsigned char>(detail[length]) & 0xC0) == 0x80) --length;
        detail.resize(length);
        detail += "...";
    }
    return Notice{kind, std::move(detail)};
}
} // namespace ClientVersionNotice
