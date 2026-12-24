// e2ee.hpp includes the firmware AsyncJobExecutionControl, which a test cannot create. This target
// links the stub of tests/stubs/async_job, so is_discarded() uses the stub class. This file sees
// only the stub class.
#include "../../../stubs/async_job/async_job.hpp"
#include "generate_key_helper.hpp"

namespace e2ee {
void generate_key(AsyncJobExecutionControl &control, bool &result);
}

bool generate_key_for_test(bool discarded) {
    AsyncJob job;
    job.was_discarded_ = discarded;
    AsyncJobExecutionControl control;
    control.job = &job;
    bool result = !discarded;
    e2ee::generate_key(control, result);
    return result;
}
