#pragma once

/// Calls e2ee::generate_key() with a stub job. If \p discarded, the job is discarded before the
/// key is saved.
bool generate_key_for_test(bool discarded);
