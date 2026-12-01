// The boot values of the upload switches (include/buddy/upload_experiment.hpp and
// include/buddy/usb_io_stats.h). The other tests set the switches, so this test is its own
// executable: it reads the values as the firmware starts with them.
#include <buddy/upload_experiment.hpp>
#include <buddy/usb_io_stats.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("upload switches: boot values") {
    using namespace upload_experiment;
    // 17 = the #5591 fix. 33 was for a 16 KB window, which gave no gain (evidence audit 2026-12-01).
    CHECK(queue_cap == 17);
    // The drive check with no lock had no measured gain: boot with the stock check.
    CHECK_FALSE(lockfree_drive_check);
    // The FatFs name cache: 0.5 s to 0.08-0.34 s per upload into a bloated directory.
    CHECK(buddy_fatfs_name_cache == 1);
}
