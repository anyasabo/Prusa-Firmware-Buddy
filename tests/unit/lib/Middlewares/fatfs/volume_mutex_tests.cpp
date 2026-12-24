// FatFs with the firmware configuration (include/buddy/ffconf.h) on the FreeRTOS host port.

#include <catch2/catch_test_macros.hpp>

#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>

extern "C" {
#include <ff.h>
#include <diskio.h>
}

namespace {

SemaphoreHandle_t io_done; // the disk operation of the first task waits for it
bool drive_present;
int disk_operations;

FATFS fs;
FRESULT results[2];
int tasks_done;

void open_file(void *param) {
    const auto index = reinterpret_cast<intptr_t>(param);
    static FIL files[2];
    results[index] = f_open(&files[index], "/a.txt", FA_READ);
    tasks_done++;
    vTaskDelete(nullptr);
}

void usb_host(void *) {
    // Both tasks have a higher priority, so both are blocked now: one in the disk operation with
    // the volume mutex, the other one waits for the mutex.
    const bool blocked = disk_operations == 1 && tasks_done == 0;

    // The drive is removed: USBH_UserProcess() unmounts, then the disk operation fails
    drive_present = false;
    f_mount(nullptr, "", 1);
    xSemaphoreGive(io_done);

    for (int i = 0; i < 100 && tasks_done < 2; i++) {
        vTaskDelay(10);
    }
    if (!blocked) {
        tasks_done = -1;
    }
    vTaskEndScheduler();
}

} // namespace

extern "C" {

DSTATUS disk_status(BYTE) { return drive_present ? 0 : STA_NOINIT; }
DSTATUS disk_initialize(BYTE pdrv) { return disk_status(pdrv); }

DRESULT disk_read(BYTE, BYTE *, LBA_t, UINT) {
    disk_operations++;
    xSemaphoreTake(io_done, portMAX_DELAY);
    return RES_ERROR;
}

DRESULT disk_write(BYTE, const BYTE *, LBA_t, UINT) { return RES_ERROR; }
DRESULT disk_ioctl(BYTE, BYTE, void *) { return RES_ERROR; }
DWORD get_fattime() { return 0; }

} // extern "C"

TEST_CASE("fatfs: unmount while a task waits for the volume", "[fatfs]") {
    // A USB drive is removed while two tasks use it (for example Connect and the media prefetch).
    // The volume mutex must stay valid for the task that waits for it.
    io_done = xSemaphoreCreateBinary();
    drive_present = true;
    disk_operations = 0;
    tasks_done = 0;
    REQUIRE(f_mount(&fs, "", 0) == FR_OK);

    const uint32_t stack = 4 * configMINIMAL_STACK_SIZE;
    xTaskCreate(open_file, "a", stack, reinterpret_cast<void *>(0), 3, nullptr);
    xTaskCreate(open_file, "b", stack, reinterpret_cast<void *>(1), 2, nullptr);
    xTaskCreate(usb_host, "usb", stack, nullptr, 1, nullptr);
    vTaskStartScheduler();

    CHECK(tasks_done == 2);
    CHECK(results[0] != FR_OK);
    CHECK(results[1] != FR_OK);
}
