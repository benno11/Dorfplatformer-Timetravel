#include "UpdateWelcome.h"
using namespace UpdateWelcome;
static_assert(initial("3.0.0 RC1", State::Unknown, false) == State::Done);
static_assert(initial("3.0.0", State::Unknown, true) == State::Pending);
static_assert(initial("3.0.0 Beta", State::Unknown, true) == State::Pending);
static_assert(initial("3.0.0 RC2", State::Done, true) == State::Done);
static_assert(initial("3.0.0 RC2", State::Pending, true) == State::Pending);
static_assert(initial("2.3.2", State::Unknown, true) == State::Unknown);
static_assert(!shouldShow("2.3.2", State::Pending));
static_assert(!shouldShow("3.0.0", State::Done));
static_assert(shouldShow("3.0.0 RC1", State::Pending));
static_assert(decode("pending") == State::Pending);
static_assert(decode("done") == State::Done);
static_assert(decode("invalid") == State::Unknown);
static_assert(decode(encode(State::Pending)) == State::Pending);
static_assert(decode(encode(State::Done)) == State::Done);
int main() {}
