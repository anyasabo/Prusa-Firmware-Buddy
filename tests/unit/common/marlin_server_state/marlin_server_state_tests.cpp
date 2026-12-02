#include <catch2/catch_test_macros.hpp>
#include <marlin_server_state.h>

using marlin_server::State;

TEST_CASE("marlin_server_state: a pause starts only from Printing and Finishing_WaitIdle") {
    for (int i = 0; i <= static_cast<int>(State::PowerPanic_AwaitingResume); ++i) {
        const State state = static_cast<State>(i);
        CAPTURE(i);
        CHECK(marlin_server::pause_can_start(state) == (state == State::Printing || state == State::Finishing_WaitIdle));
    }
}

TEST_CASE("marlin_server_state: the pause states give no second pause") {
    // The load cell overload stays while the planner finishes its moves. Pausing_WaitIdle is a printing state,
    // so the overload check runs there, but the print must not pause (and report) a second time.
    CHECK(marlin_server::is_printing_state(State::Pausing_WaitIdle));
    CHECK_FALSE(marlin_server::pause_can_start(State::Pausing_WaitIdle));
    CHECK_FALSE(marlin_server::pause_can_start(State::Pausing_Begin));
    CHECK_FALSE(marlin_server::pause_can_start(State::Paused));
}
