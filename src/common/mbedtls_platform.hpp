#pragma once

/// Initialize the PSA crypto core once at boot, before the tasks that use it start. It needs the
/// hardware RNG (hw_rng_init()), because it seeds the PSA random generator.
///
/// If the init fails, the PSA calls that need it fail later (PSA_ERROR_BAD_STATE): TLS, E2EE and
/// encrypted transfers do not work, but the printer runs. Hash operations work without the init.
void crypto_init();
