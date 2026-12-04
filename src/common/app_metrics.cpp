#include <inttypes.h>
#include <algorithm>
#include "app_metrics.h"
#include "metric.h"
#include <bsod/bsod.h>
#include <logging/log.hpp>
#include <common/sensor_data.hpp>
#include <version/version.hpp>
#include "FreeRTOS.h"
#include "cmsis_os.h"
#include "malloc.h"
#include "heap.h"
#include <utils/variant_utils.hpp>
#include <adc.hpp>
#include <option/has_fork_diagnostics.h>
#include <option/has_door_sensor.h>
#include <option/has_local_bed.h>
#include <option/has_cyphal_metrics.h>
#if HAS_CYPHAL_METRICS()
    // #error dead code found by automatic analyses (see BFW-5461)
    #include <cyphal_task.hpp>
#endif /* HAS_CYPHAL_METRICS() */
#include <option/has_advanced_power.h>
#if HAS_ADVANCED_POWER()
    #include "advanced_power.hpp"
#endif // HAS_ADVANCED_POWER()
#include "timing.h"
#include <syslog/syslog_transport.hpp>
#include <stdint.h>
#include <device/board.h>
#include "printers.h"
#include "MarlinPin.h"
#include "otp.hpp"
#include <array>
#include "filament.hpp"
#include <common/marlin_vars.hpp>
#include "marlin_server.hpp"
#include "config_features.h"
#include <option/has_mmu2.h>
#include <metric_handlers.h>
#include <utils/timing/rate_limiter.hpp>
#include <utils/overloaded_visitor.hpp>

#include <Marlin/src/module/temperature.h>
#include <Marlin/src/module/planner.h>
#include <Marlin/src/module/stepper.h>
#include <Marlin/src/feature/power.h>
#include <Marlin/src/feature/phase_stepping/debug_events.hpp>

#include <config_store/store_instance.hpp>
#include <option/has_loadcell.h>
#if HAS_LOADCELL()
    #include <Marlin/src/feature/prusa/e-stall_detector.h>
#endif
#if AXIS_IS_TMC(E0)
    #include <Marlin/src/module/stepper/indirection.h>
    #include "tmc_drv_status.hpp"
#endif
#include <option/has_toolchanger.h>

#if BOARD_IS_XLBUDDY()
    #include <puppies/Dwarf.hpp>
    #include <Marlin/src/module/prusa/toolchanger.h>
#endif

using namespace buddy::metrics;

LOG_COMPONENT_REF(Metrics);

namespace {

void RecordRuntimeStats() {
    METRIC_DEF(fw_version, "fw_version", METRIC_VALUE_STRING, 65535, METRIC_ENABLED);
    metric_record_string(&fw_version, "%s", version::project_version_full);

    METRIC_DEF(buddy_revision, "buddy_revision", METRIC_VALUE_STRING, 65534, METRIC_ENABLED);
    if (metric_record_is_due(&buddy_revision)) {
        metric_record_string(&buddy_revision, "%u", otp_get_board_revision().value_or(0));
    }

    METRIC_DEF(buddy_bom, "buddy_bom", METRIC_VALUE_STRING, 65533, METRIC_ENABLED);
    if (metric_record_is_due(&buddy_bom)) {
        metric_record_string(&buddy_bom, "%u", otp_get_bom_id().value_or(0));
    }

    METRIC_DEF(metric_current_filament, "filament", METRIC_VALUE_STRING, 10 * 1007, METRIC_ENABLED);

    if (metric_record_is_due(&metric_current_filament)) { // the lookup is too costly for each loop pass
        metric_record_string(&metric_current_filament, "%s", FilamentType::for_tool(VirtualToolIndex::currently_selected()).parameters().name.data());
    }

    METRIC_DEF(stack, "stack", METRIC_VALUE_CUSTOM, 0, METRIC_ENABLED); // Thread stack usage
    constexpr const uint32_t STACK_RUNTIME_RECORD_INTERVAL_MS = 3000;
    static auto should_record_stack_runtime = RateLimiter<uint32_t>(STACK_RUNTIME_RECORD_INTERVAL_MS);
    if (should_record_stack_runtime.check(ticks_ms())) {
        static TaskStatus_t task_statuses[18] = {};

        uint32_t total_run_time = 0;
        int count = uxTaskGetSystemState(task_statuses, std::size(task_statuses), &total_run_time);
        release_assert(count); // increase task_statuses size if this fails

#if HAS_FORK_DIAGNOSTICS() // not on the MINI (ProjectOptions.cmake)
        // EXPERIMENT (upload-experiments): CPU time of each task since the last record, in
        // permille of the run-time counter (FreeRTOSConfig.h, the 32-bit DWT cycle counter;
        // unsigned differences are correct while the interval is shorter than the ~25.6 s wrap),
        // and the task's current priority. A task that is new since the last record gets no value.
        // After a gap of more than 20 s (metrics off, Marlin busy) the counter can have wrapped:
        // skip that record. A value above 1000 (a task handle reused by a new task) is dropped.
        // The arrays are static: only this task runs this code, and the Marlin stack is tight.
        METRIC_DEF(task_cpu, "task_cpu", METRIC_VALUE_CUSTOM, 0, METRIC_ENABLED);
        static TaskHandle_t prev_handle[std::size(task_statuses)] = {};
        static uint32_t prev_counter[std::size(task_statuses)] = {};
        static uint32_t prev_total = 0;
        static uint32_t prev_ms = 0;
        static TaskHandle_t new_handle[std::size(task_statuses)];
        static uint32_t new_counter[std::size(task_statuses)];
        // Field t: cumulative CPU ms of the task (a counter: use rate() or increase()). The time
        // of a skipped record (a gap of more than 20 s) is not added.
        static uint64_t prev_cum[std::size(task_statuses)] = {};
        static uint64_t new_cum[std::size(task_statuses)];
        const uint32_t now_ms = ticks_ms();
        const uint32_t total_delta = total_run_time - prev_total;
        const bool have_prev_total = prev_total != 0 && now_ms - prev_ms <= 20000;
        prev_total = total_run_time;
        prev_ms = now_ms;
        std::fill(std::begin(new_handle), std::end(new_handle), nullptr);
        std::fill(std::begin(new_counter), std::end(new_counter), 0);
        std::fill(std::begin(new_cum), std::end(new_cum), 0);
        const uint32_t cycles_per_ms = SystemCoreClock / 1000;
        for (int idx = 0; idx < count; idx++) {
            const TaskStatus_t &ts = task_statuses[idx];
            new_handle[idx] = ts.xHandle;
            new_counter[idx] = ts.ulRunTimeCounter;
            for (size_t j = 0; j < std::size(prev_handle); j++) {
                if (prev_handle[j] == ts.xHandle && ts.xHandle != nullptr) {
                    new_cum[idx] = prev_cum[j];
                    if (!have_prev_total || total_delta == 0) {
                        break;
                    }
                    const uint32_t delta = ts.ulRunTimeCounter - prev_counter[j];
                    const uint32_t permille = static_cast<uint32_t>(static_cast<uint64_t>(delta) * 1000 / total_delta);
                    if (permille > 1000) {
                        break;
                    }
                    new_cum[idx] += delta;
                    metric_record_custom(&task_cpu, ",n=%.7s c=%ui,p=%ui,t=%ui", ts.pcTaskName, static_cast<unsigned>(permille), static_cast<unsigned>(ts.uxCurrentPriority),
                        static_cast<unsigned>(new_cum[idx] / cycles_per_ms));
                    break;
                }
            }
        }
        std::copy(std::begin(new_handle), std::end(new_handle), std::begin(prev_handle));
        std::copy(std::begin(new_counter), std::end(new_counter), std::begin(prev_counter));
        std::copy(std::begin(new_cum), std::end(new_cum), std::begin(prev_cum));
#endif

        for (int idx = 0; idx < count; idx++) {
            const char *task_name = task_statuses[idx].pcTaskName;

            // Report stack usage
            const char *stack_base = (char *)task_statuses[idx].pxStackBase;
            size_t s = 0;
            /* We can only report free stack space for heap-allocated stack frames. */
            if (mem_is_heap_allocated(stack_base)) {
                s = malloc_usable_size((void *)stack_base);
            }
            // t: stack size in bytes (0 for a static stack), m: free stack low-water mark in words,
            // b: the same low-water mark in bytes. t and m keep their old (float) type.
            // FreeRTOS 11: usStackHighWaterMark is configSTACK_DEPTH_TYPE (32 bits), so m uses %u.
            metric_record_custom(&stack, ",n=%.7s t=%i,m=%u,b=%ui", task_name, s, static_cast<unsigned>(task_statuses[idx].usStackHighWaterMark),
                static_cast<unsigned>(task_statuses[idx].usStackHighWaterMark * sizeof(StackType_t)));
        }
    }

    /// Cumulative count of UDP datagrams that the syslog transports (metrics and log) dropped.
    METRIC_DEF(metric_syslog_drop, "syslog_drop", METRIC_VALUE_INTEGER, 1009, METRIC_ENABLED);
    metric_record_integer(&metric_syslog_drop, static_cast<int>(syslog_dropped_datagrams.load(std::memory_order_relaxed)));

    METRIC_DEF(heap, "heap", METRIC_VALUE_CUSTOM, 503, METRIC_ENABLED);
    // heap_min: the lowest free heap since boot, for a near miss of "Out of heap memory". The heap is
    // newlib's malloc, so FreeRTOS's xPortGetMinimumEverFreeHeapSize() does not exist. free: the
    // lowest value of the samples of heap (each 503 ms), so a short dip between two samples is not
    // in it. brk: the space that sbrk has not given to malloc yet. newlib-nano never gives space
    // back to sbrk, so this value is exact and is its own minimum since boot.
    METRIC_DEF(heap_min, "heap_min", METRIC_VALUE_CUSTOM, 5000, METRIC_ENABLED);
    static size_t heap_free_min = SIZE_MAX;
    if (metric_record_is_due(&heap)) { // xPortGetFreeHeapSize() walks the free list (mallinfo)
        const size_t heap_free = xPortGetFreeHeapSize();
        heap_free_min = std::min(heap_free_min, heap_free);
        metric_record_custom(&heap, " free=%zui,total=%zui", heap_free, static_cast<size_t>(heap_total_size()));
    }
    if (heap_free_min != SIZE_MAX) {
        // At most " free=4294967295i,brk=4294967295i": 33 characters.
        metric_record_custom(&heap_min, " free=%ui,brk=%ui", static_cast<unsigned>(heap_free_min), static_cast<unsigned>(heap_bytes_remaining()));
    }

    // Config store metrics (BFW-7758)
    {
        // Should be same for all store metrics (so that we can get synchronized datapoints in Grafana)
        // Should not be a "whole second" number to reduce metrics bursts when a lot of metrics get reported at the same time, overflowing buffers
        static constexpr uint32_t store_metrics_interval_ms = 5051;

        /// Cumulative count of config store migrations since printer start
        METRIC_DEF(store_migrations, "store_migrations", METRIC_VALUE_INTEGER, store_metrics_interval_ms, METRIC_ENABLED);
        metric_record_integer(&store_migrations, config_store().get_backend().bank_migration_count());

        /// Cumulative count of bytes written to EEPROM by config_store since printer start
        METRIC_DEF(store_bytes, "store_bytes", METRIC_VALUE_INTEGER, store_metrics_interval_ms, METRIC_ENABLED);
        metric_record_integer(&store_bytes, EEPROMInstance().bytes_written());

        /// Cumulative count of items written to EEPROM by config_store since printer start (outside of bank migrations)
        METRIC_DEF(store_items, "store_items", METRIC_VALUE_INTEGER, store_metrics_interval_ms, METRIC_ENABLED);
        metric_record_integer(&store_items, config_store().get_backend().item_write_count());
    }

#if HAS_CYPHAL_METRICS()
    // #error dead code found by automatic analyses (see BFW-5461)
    METRIC_DEF(can_error_log, "can_error_log", METRIC_VALUE_INTEGER, 505, METRIC_ENABLED);
    metric_record_integer(&can_error_log, can::cyphal::cyphal_task.get_error_log());
#endif /* HAS_CYPHAL_METRICS() */
}

void RecordMarlinVariables() {
    METRIC_DEF(is_printing, "is_printing", METRIC_VALUE_INTEGER, 5000, METRIC_ENABLED);
    metric_record_integer(&is_printing, printingIsActive() ? 1 : 0);

#if HAS_TOOLCHANGER()
    METRIC_DEF(active_extruder_metric, "active_extruder", METRIC_VALUE_INTEGER, 1000, METRIC_ENABLED);
    metric_record_integer(&active_extruder_metric, active_extruder);
#endif

#if HAS_TEMP_HEATBREAK
    METRIC_DEF(heatbreak, "temp_hbr", METRIC_VALUE_CUSTOM, 0, METRIC_ENABLED); // float value, tag "n": extruder index, tag "a": is active extruder
    static auto heatbreak_should_record = RateLimiter<uint32_t>(1000);
    if (heatbreak_should_record.check(ticks_ms())) {
        for (auto tool : PhysicalToolIndex::all().skip_all_disabled()) {
            metric_record_custom(&heatbreak, ",n=%i,a=%i value=%.2f", tool.to_raw(), stdext::holds_value(PhysicalToolIndex::currently_selected(), tool), static_cast<double>(thermalManager.degHeatbreak(tool)));
        }
    }
#endif

#if HAS_TEMP_BOARD
    {
        METRIC_DEF(board, "temp_brd", METRIC_VALUE_FLOAT, 1000 - 9, METRIC_ENABLED);
        metric_record_float(&board, sensor_data().boardTemp.load());
    }
#endif

    // These temperature metrics go outside of Marlin and are filtered and converted here
    {
        METRIC_DEF(mcu, "temp_mcu", METRIC_VALUE_INTEGER, 1000, METRIC_ENABLED);
        metric_record_integer(&mcu, static_cast<int>(sensor_data().MCUTemp.load()));
    }

#if BOARD_IS_XLBUDDY()
    {
        METRIC_DEF(sandwich, "temp_sandwich", METRIC_VALUE_FLOAT, 1000 - 10, METRIC_DISABLED);
        metric_record_float(&sandwich, sensor_data().sandwichTemp.load());
    }
    if (prusa_toolchanger.is_splitter_enabled()) {
        METRIC_DEF(splitter, "temp_splitter", METRIC_VALUE_FLOAT, 1000 - 11, METRIC_DISABLED);
        metric_record_float(&splitter, sensor_data().splitterTemp.load());
    }
#endif

    METRIC_DEF(metric_nozzle_pwm, "nozzle_pwm", METRIC_VALUE_INTEGER, 1000, METRIC_ENABLED);
    metric_record_integer(&metric_nozzle_pwm, thermalManager.nozzle_pwm);

#if HAS_LOCAL_BED()
    METRIC_DEF(metric_bed_pwm, "bed_pwm", METRIC_VALUE_INTEGER, 1000, METRIC_ENABLED);
    metric_record_integer(&metric_bed_pwm, thermalManager.bed_pwm);
#endif

    METRIC_DEF(bed, "temp_bed", METRIC_VALUE_FLOAT, 2000 + 23, METRIC_DISABLED);
    metric_record_float(&bed, thermalManager.degBed());

    METRIC_DEF(target_bed, "ttemp_bed", METRIC_VALUE_INTEGER, 1000, METRIC_DISABLED);
    metric_record_integer(&target_bed, thermalManager.degTargetBed());

    METRIC_DEF(nozzle, "temp_noz", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);
    static auto nozzle_should_record = RateLimiter<uint32_t>(1000 - 10);
    if (nozzle_should_record.check(ticks_ms())) {
        for (auto tool : PhysicalToolIndex::all().skip_all_disabled()) {
            metric_record_custom(&nozzle, ",n=%i,a=%i value=%.2f", tool.to_raw(), stdext::holds_value(PhysicalToolIndex::currently_selected(), tool), static_cast<double>(thermalManager.degHotend(tool)));
        }
    }

    METRIC_DEF(target_nozzle, "ttemp_noz", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);
    static auto target_nozzle_should_record = RateLimiter<uint32_t>(1000 + 9);
    if (target_nozzle_should_record.check(ticks_ms())) {
        for (auto tool : PhysicalToolIndex::all().skip_all_disabled()) {
            metric_record_custom(&target_nozzle, ",n=%i,a=%i value=%ii", tool.to_raw(), stdext::holds_value(PhysicalToolIndex::currently_selected(), tool), thermalManager.degTargetHotend(tool));
        }
    }

#if PRINTER_IS_PRUSA_iX()
    METRIC_DEF(temp_psu, "temp_psu", METRIC_VALUE_FLOAT, 1100, METRIC_ENABLED);
    metric_record_float(&temp_psu, thermalManager.deg_psu());

    METRIC_DEF(temp_ambient, "temp_ambient", METRIC_VALUE_FLOAT, 1100, METRIC_ENABLED);
    metric_record_float(&temp_ambient, thermalManager.deg_ambient());
#endif

#if HAS_DOOR_SENSOR()
    {
        METRIC_DEF(door_sensor, "door_sensor", METRIC_VALUE_INTEGER, 1100, METRIC_ENABLED);
        metric_record_integer(&door_sensor, sensor_data().door_sensor_detailed_state.load().raw_data);
    }
#endif

    METRIC_DEF(fan_speed, "fan_speed", METRIC_VALUE_INTEGER, 501, METRIC_DISABLED);
    metric_record_integer(&fan_speed, thermalManager.print_fan_speed);

#if HAS_TEMP_HEATBREAK_CONTROL
    {
        METRIC_DEF(heatbreak_fan_speed, "fan_hbr_speed", METRIC_VALUE_INTEGER, 502, METRIC_DISABLED);
        metric_record_integer(&heatbreak_fan_speed, static_cast<int>(sensor_data().heatbreak_fan_pwm.load()));
    }
#endif

    METRIC_DEF(ipos_x, "ipos_x", METRIC_VALUE_INTEGER, 10, METRIC_DISABLED);
    metric_record_integer(&ipos_x, stepper.position_from_startup(AxisEnum::X_AXIS));
    METRIC_DEF(ipos_y, "ipos_y", METRIC_VALUE_INTEGER, 10, METRIC_DISABLED);
    metric_record_integer(&ipos_y, stepper.position_from_startup(AxisEnum::Y_AXIS));
    METRIC_DEF(ipos_z, "ipos_z", METRIC_VALUE_INTEGER, 10, METRIC_DISABLED);
    metric_record_integer(&ipos_z, stepper.position_from_startup(AxisEnum::Z_AXIS));

    METRIC_DEF(pos_x, "pos_x", METRIC_VALUE_FLOAT, 11, METRIC_DISABLED);
    METRIC_DEF(pos_y, "pos_y", METRIC_VALUE_FLOAT, 11, METRIC_DISABLED);
    METRIC_DEF(pos_z, "pos_z", METRIC_VALUE_FLOAT, 11, METRIC_DISABLED);
    // The metrics are off by default: get the position only if one of them will record.
    if (metric_record_is_due(&pos_x) || metric_record_is_due(&pos_y) || metric_record_is_due(&pos_z)) {
        xyz_pos_t pos;
        planner.get_axis_position_mm(pos);
        metric_record_float(&pos_x, pos[X_AXIS]);
        metric_record_float(&pos_y, pos[Y_AXIS]);
        metric_record_float(&pos_z, pos[Z_AXIS]);
    }

    /// Integer that increases/changes every time a motor stall is detected - meaning the planner has run out of commands.
    /// If this is encountered during printing, it might be a cause of print artefacts
    METRIC_DEF(metric_stepper_stall, "stp_stall", METRIC_VALUE_INTEGER, 100, METRIC_ENABLED);
    metric_record_integer(&metric_stepper_stall, PreciseStepping::stall_count);

    /// Planner buffer metrics.
    /// plan_cnt: cumulative move blocks consumed (monotonic, consumer computes deltas)
    /// plan_min: minimum nonbusy_movesplanned() observed per window (reset-on-read)
    /// plan_unopt: cumulative blocks consumed before the planner marked them as
    ///             fully optimized (monotonic, consumer computes deltas)
    METRIC_DEF(metric_planner_block_count, "plan_cnt", METRIC_VALUE_INTEGER, 1000, METRIC_ENABLED);
    METRIC_DEF(metric_planner_min_depth, "plan_min", METRIC_VALUE_INTEGER, 100, METRIC_DISABLED);
    METRIC_DEF(metric_planner_unoptimized, "plan_unopt", METRIC_VALUE_INTEGER, 1000, METRIC_ENABLED);

    const uint32_t plan_count = PreciseStepping::planner_block_count.load(std::memory_order_relaxed);
    metric_record_integer(&metric_planner_block_count, plan_count);

    // Reset the minimum only when it records. Else each loop pass resets it, and the value covers
    // one pass, not the window of the metric.
    if (metric_record_is_due(&metric_planner_min_depth)) {
        const uint8_t plan_min = PreciseStepping::planner_min_depth.exchange(UINT8_MAX, std::memory_order_relaxed);
        metric_record_integer(&metric_planner_min_depth, plan_min);
    }

    metric_record_integer(&metric_planner_unoptimized, PreciseStepping::planner_unoptimized_count.load(std::memory_order_relaxed));

#if ENABLED(SLOWDOWN)
    /// Cumulative count of blocks where the SLOWDOWN mechanism reduced feedrate
    METRIC_DEF(metric_planner_slowdown, "plan_slow", METRIC_VALUE_INTEGER, 100, METRIC_DISABLED);
    metric_record_integer(&metric_planner_slowdown, Planner::slowdown_count.load(std::memory_order_relaxed));
#endif

    /// Position of the last executed gcode in the media stream
    METRIC_DEF(metric_sdpos, "sdpos", METRIC_VALUE_INTEGER, 100, METRIC_ENABLED);
    metric_record_integer(&metric_sdpos, marlin_vars().media_position.get());

    /// Executed gcode count since printer start
    METRIC_DEF(metric_cmdcnt, "cmdcnt", METRIC_VALUE_INTEGER, 100, METRIC_ENABLED);
    metric_record_integer(&metric_cmdcnt, GCodeQueue::executed_commmand_count);

#if HAS_BED_PROBE
    METRIC_DEF(adj_z, "adj_z", METRIC_VALUE_FLOAT, 1500, METRIC_ENABLED);
    metric_record_float(&adj_z, probe_offset.z);
#endif

#if ENABLED(AUTO_POWER_CONTROL)
    METRIC_DEF(heater_enabled, "heater_enabled", METRIC_VALUE_INTEGER, 1500, METRIC_ENABLED);
    metric_record_integer(&heater_enabled, powerManager.is_power_needed());
#endif
}

#if HAS_ADVANCED_POWER()
    #if BOARD_IS_XBUDDY()
void RecordPowerStats() {
    {
        METRIC_DEF(bed_voltage, "bed_voltage", METRIC_VALUE_FLOAT, 1001, METRIC_ENABLED);
        metric_record_float(&bed_voltage, sensor_data().bed_voltage.load());
    }
    {
        METRIC_DEF(heater_voltage, "heater_voltage", METRIC_VALUE_FLOAT, 1003, METRIC_ENABLED);
        metric_record_float(&heater_voltage, sensor_data().heater_voltage.load());
    }
    {
        METRIC_DEF(heater_current, "heater_current", METRIC_VALUE_FLOAT, 1005, METRIC_ENABLED);
        metric_record_float(&heater_current, sensor_data().heater_current.load());
    }
    {
        METRIC_DEF(input_current, "input_current", METRIC_VALUE_FLOAT, 1007, METRIC_ENABLED);
        metric_record_float(&input_current, sensor_data().input_current.load());
    }
        #if HAS_MMU2()
    {
        METRIC_DEF(metric_mmu_i, "cur_mmu_imp", METRIC_VALUE_FLOAT, 1008, METRIC_ENABLED);
        metric_record_float(&metric_mmu_i, sensor_data().mmuCurrent.load());
    }
        #endif
    METRIC_DEF(metric_oc_nozzle_fault, "oc_nozz", METRIC_VALUE_INTEGER, 1010, METRIC_ENABLED);
    metric_record_integer(&metric_oc_nozzle_fault, advancedpower.HeaterOvercurentFaultDetected());
    METRIC_DEF(metric_oc_input_fault, "oc_inp", METRIC_VALUE_INTEGER, 1011, METRIC_ENABLED);
    metric_record_integer(&metric_oc_input_fault, advancedpower.OvercurrentFaultDetected());
}
    #elif BOARD_IS_XLBUDDY()
void RecordPowerStats() {
    METRIC_DEF(metric_splitter_5V_current, "splitter_5V_current", METRIC_VALUE_FLOAT, 1000, METRIC_ENABLED);
    metric_record_float(&metric_splitter_5V_current, advancedpower.GetDwarfSplitter5VCurrent());

    {
        METRIC_DEF(metric_24VVoltage, "24VVoltage", METRIC_VALUE_FLOAT, 1001, METRIC_ENABLED);
        metric_record_float(&metric_24VVoltage, sensor_data().inputVoltage.load());
    }
    {
        METRIC_DEF(metric_5VVoltage, "5VVoltage", METRIC_VALUE_FLOAT, 1002, METRIC_ENABLED);
        metric_record_float(&metric_5VVoltage, sensor_data().sandwich5VVoltage.load());
    }
    {
        METRIC_DEF(metric_Sandwitch5VCurrent, "Sandwitch5VCurrent", METRIC_VALUE_FLOAT, 1003, METRIC_ENABLED);
        metric_record_float(&metric_Sandwitch5VCurrent, sensor_data().sandwich5VCurrent.load());
    }
    {
        METRIC_DEF(metric_xlbuddy5VCurrent, "xlbuddy5VCurrent", METRIC_VALUE_FLOAT, 1004, METRIC_ENABLED);
        metric_record_float(&metric_xlbuddy5VCurrent, sensor_data().buddy5VCurrent.load());
    }
}
    #else
        #error "This board doesn't support ADVANCED_POWER"
    #endif

#endif // HAS_ADVANCED_POWER()

void RecordPrintFilename() {
    METRIC_DEF(file_name, "print_filename", METRIC_VALUE_STRING, 5000, METRIC_ENABLED);
    if (marlin_vars().print_state != marlin_server::State::Idle) {
        // The docstring for media_print_filename() advises against using this function; however, there is currently no replacement for it.
        metric_record_string(&file_name, "%s", marlin_vars().media_LFN.get_ptr());
    } else {
        metric_record_string(&file_name, "");
    }
}

#if BOARD_IS_XLBUDDY()
void record_dwarf_internal_temperatures() {
    {
        METRIC_DEF(metric_dwarfBoardTemperature, "dwarf_board_temp", METRIC_VALUE_INTEGER, 1001, METRIC_ENABLED);
        metric_record_integer(&metric_dwarfBoardTemperature, static_cast<int>(SensorData::head_pcb_temperature()));
    }
    {
        METRIC_DEF(metric_dwarfMCUTemperature, "dwarf_mcu_temp", METRIC_VALUE_INTEGER, 1001, METRIC_DISABLED);
        metric_record_integer(&metric_dwarfMCUTemperature, static_cast<int>(SensorData::head_mcu_temperature()));
    }

    // All MCU temperatures
    METRIC_DEF(mcu, "dwarfs_mcu_temp", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED); // float value, tag "n": extruder index, tag "a": is active extruder
    static auto mcu_should_record = RateLimiter<uint32_t>(1002);
    if (mcu_should_record.check(ticks_ms())) {
        for (auto tool : PhysicalToolIndex::all().skip_all_disabled()) {
            metric_record_custom(&mcu, ",n=%i,a=%i value=%i", tool.to_raw(), stdext::holds_value(PhysicalToolIndex::currently_selected(), tool), static_cast<int>(buddy::puppies::dwarfs[tool].get_mcu_temperature()));
        }
    }

    // All board temperatures
    METRIC_DEF(board, "dwarfs_board_temp", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED); // float value, tag "n": extruder index, tag "a": is active extruder
    static auto board_should_record = RateLimiter<uint32_t>(1003);
    if (board_should_record.check(ticks_ms())) {
        for (auto tool : PhysicalToolIndex::all().skip_all_disabled()) {
            metric_record_custom(&board, ",n=%i,a=%i value=%i", tool.to_raw(), stdext::holds_value(PhysicalToolIndex::currently_selected(), tool), static_cast<int>(buddy::puppies::dwarfs[tool].get_board_temperature()));
        }
    }
}
#endif

#if HAS_PHASE_STEPPING()
METRIC_DEF(ps_stalled, "ps_stall", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);
METRIC_DEF(ps_speed_change, "ps_spd_chng", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);

void record_ps_debug_events() {
    using namespace phase_stepping;
    size_t send = 0;
    while (!debug_events_queue.isEmpty()) {
        const auto event = debug_events_queue.dequeue();
        if (marlin_server::is_printing()) {
            // Only send the metrics when we are printing - we don't care for stalls when we don't move
            std::visit(Overloaded {
                           [](const SuddenSpeedChange &e) {
                               metric_record_custom_at_time(&ps_speed_change, e.timestamp, " ax=\"%c\",from=%.1f,to=%.1f",
                                   e.axis,
                                   static_cast<double>(e.original_speed),
                                   static_cast<double>(e.new_speed));
                           },
                           [](const Stalled &e) {
                               metric_record_custom_at_time(&ps_stalled, e.timestamp, " ax=\"%c\",its=%lu",
                                   e.axis,
                                   e.number_of_iteration);
                           } },
                event);
            ++send;
        }
    }
    if (send > 0) {
        log_info(Metrics, "Sent %zu phstep debug events", send);
    }
}

// Cumulative counts of the phase stepping problem events for each axis since boot (see
// phase_stepping::ProblemCounts). Also outside of a print. Use the increase over time.
// ps_stalls: Stalled events. ps_stall_its: refreshes of the axis with no target (each axis is
// refreshed at 20 kHz on the CORE One, thus 50 us each, and at 10 kHz with burst stepping). ps_spd_chgs: SuddenSpeedChange events (more than 20 mm/s).
// ps_spd_big: SuddenSpeedChange events of more than 100 mm/s.
// ps_bus_busy: refreshes that sent nothing because a task held or wanted the driver bus (for example
// a register read for tmc_e). ps_late: refreshes that sent nothing because the ISR ran too late. The
// first refresh after each start of the timer can also count as late, so ps_late grows by at most
// one at each start of phase stepping (boot, homing, calibration).
// Not counted: the refreshes that the rest fast path (M9959 P1) or a relaxed stop skips. With P1, an
// axis at rest tries the bus only once in 20 refreshes. An enable or disable of an axis can add
// ps_bus_busy for the other axis (driver register access). For an A/B test of tmc_e, compare windows at the same P and
// with no homing or calibration.
// With burst stepping, no refresh takes the bus, so ps_bus_busy stays 0.
METRIC_DEF(ps_stalls, "ps_stalls", METRIC_VALUE_CUSTOM, 10'000, METRIC_ENABLED);
METRIC_DEF(ps_stall_its, "ps_stall_its", METRIC_VALUE_CUSTOM, 10'000, METRIC_ENABLED);
METRIC_DEF(ps_spd_chgs, "ps_spd_chgs", METRIC_VALUE_CUSTOM, 10'000, METRIC_ENABLED);
METRIC_DEF(ps_spd_big, "ps_spd_big", METRIC_VALUE_CUSTOM, 10'000, METRIC_ENABLED);
METRIC_DEF(ps_bus_busy, "ps_bus_busy", METRIC_VALUE_CUSTOM, 10'000, METRIC_ENABLED);
METRIC_DEF(ps_late, "ps_late", METRIC_VALUE_CUSTOM, 10'000, METRIC_ENABLED);

void record_ps_problem_counts() {
    using namespace phase_stepping;
    const auto record = [](metric_t &metric, std::atomic<uint32_t> ProblemCounts::*counter) {
        // At most " x=4294967295i,y=4294967295i": 28 characters.
        metric_record_custom(&metric, " x=%ui,y=%ui",
            static_cast<unsigned>((problem_counts[0].*counter).load(std::memory_order_relaxed)),
            static_cast<unsigned>((problem_counts[1].*counter).load(std::memory_order_relaxed)));
    };
    record(ps_stalls, &ProblemCounts::stalls);
    record(ps_stall_its, &ProblemCounts::stalled_refreshes);
    record(ps_spd_chgs, &ProblemCounts::speed_changes);
    record(ps_spd_big, &ProblemCounts::big_speed_changes);
    record(ps_bus_busy, &ProblemCounts::bus_busy_refreshes);
    record(ps_late, &ProblemCounts::late_refreshes);
}
#endif

/// The extruder drive, to tell a feed problem (no resistance) from a drive problem (resistance)
/// when the filament stops. Two metrics:
/// - e_stall (1 s, on): what the E-stall filter on the load cell saw since the last point: the
///   peak filter output (p), the samples over the detection threshold (o) and all samples (n),
///   and whether the detector is enabled (e) and blocked (b). The firmware reacts only when many
///   samples are over the threshold in a short time; this shows how close it came. b > 0 marks
///   filament load and unload, M600, auto-retract and MMU operations. Samples during homing and
///   probing are counted too, and nothing here marks them (use the time or the printer state).
/// - tmc_e (1 s, off by default, M331 tmc_e): DRV_STATUS of the E driver: the StallGuard load
///   value (sg, lower = more load; valid only while the motor moves fast enough in spreadCycle),
///   the actual current scale (cs), standstill (s), overtemperature warning (w) and shutdown (x),
///   open load on coil A or B (a, b: can mean a broken motor wire, but it is information only and
///   can be set falsely in fast motion and at standstill) and a short to ground (g, either coil).
///   A failed read (all ones or all zeros) gives only bad=1. Off by
///   default: during a read the TMC bus lock makes phase stepping skip X/Y updates.
///   Not on printers with a toolchanger: there the E driver is behind Modbus (puppy task only).
/// RateLimiter, not metric_record_is_due(): is_due stays true when the metric queue is full, and
/// then each loop would read the driver and reset the observation.
void record_e_motor() {
#if HAS_LOADCELL()
    METRIC_DEF(metric_e_stall, "e_stall", METRIC_VALUE_CUSTOM, 0, METRIC_ENABLED);
    static auto e_stall_should_record = RateLimiter<uint32_t>(1000);
    if (metric_e_stall.enabled && e_stall_should_record.check(ticks_ms())) {
        auto &emsd = EMotorStallDetector::Instance();
        const auto o = emsd.TakeObservation();
        metric_record_custom(&metric_e_stall, " p=%.0f,o=%" PRIu32 "i,n=%" PRIu32 "i,e=%ii,b=%ii",
            (double)o.peak, o.over_threshold, o.samples, emsd.Enabled() ? 1 : 0, emsd.Blocked());
    }
#endif
#if AXIS_IS_TMC(E0) && AXIS_DRIVER_TYPE_E0(TMC2130) && !HAS_TOOLCHANGER()
    METRIC_DEF(metric_tmc_e, "tmc_e", METRIC_VALUE_CUSTOM, 0, METRIC_DISABLED);
    // The duration of each DRV_STATUS call for tmc_e [us]. It contains the whole time that phase stepping
    // cannot refresh, plus a wait for the mutex and for a starved ISR: an upper limit.
    METRIC_DEF(metric_tmc_e_us, "tmc_e_us", METRIC_VALUE_INTEGER, 0, METRIC_ENABLED);
    static auto tmc_e_should_record = RateLimiter<uint32_t>(1000);
    if (metric_tmc_e.enabled && tmc_e_should_record.check(ticks_ms())) {
        const uint32_t read_start_us = ticks_us();
        const uint32_t ds = stepperE0.DRV_STATUS();
        metric_record_integer(&metric_tmc_e_us, static_cast<int>(ticks_diff(ticks_us(), read_start_us)));
        if (!buddy::drv_status_valid(ds)) {
            metric_record_custom(&metric_tmc_e, " bad=1i");
        } else {
            const auto d = buddy::decode_drv_status(ds);
            // At most " sg=1023i,cs=31i,s=1i,w=1i,x=1i,a=1i,b=1i,g=1i": 46 characters (limit 47)
            metric_record_custom(&metric_tmc_e, " sg=%ui,cs=%ui,s=%ii,w=%ii,x=%ii,a=%ii,b=%ii,g=%ii",
                static_cast<unsigned>(d.sg_result), static_cast<unsigned>(d.cs_actual), d.standstill, d.overtemp_warning,
                d.overtemp_shutdown, d.open_load_a, d.open_load_b, d.short_to_ground);
        }
    }
#endif
}

} // namespace

void buddy::metrics::record() {
    if (!are_metrics_enabled()) {
        return;
    }

#if HAS_PHASE_STEPPING()
    record_ps_debug_events();
    record_ps_problem_counts();
#endif
    RecordMarlinVariables();
    record_e_motor();
    RecordRuntimeStats();
    RecordPrintFilename();
#if HAS_ADVANCED_POWER()
    RecordPowerStats();
#endif
#if BOARD_IS_XLBUDDY()
    record_dwarf_internal_temperatures();
#endif
}
