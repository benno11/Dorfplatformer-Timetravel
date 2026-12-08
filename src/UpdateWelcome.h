#pragma once
#include <string_view>

namespace UpdateWelcome {
enum class State { Unknown, Pending, Done };

constexpr bool version3(std::string_view version) {
    return version.size() >= 2 && version.substr(0,2) == "3.";
}
constexpr State initial(std::string_view current, State stored, bool priorInstall) {
    if (!version3(current)) return stored;
    if (stored != State::Unknown) return stored;
    return priorInstall ? State::Pending : State::Done;
}
constexpr State decode(std::string_view marker) {
    return marker == "pending" ? State::Pending : marker == "done" ? State::Done : State::Unknown;
}
constexpr const char* encode(State value) {
    return value == State::Pending ? "pending" : value == State::Done ? "done" : "";
}
constexpr bool shouldShow(std::string_view current, State value) {
    return version3(current) && value == State::Pending;
}
}
