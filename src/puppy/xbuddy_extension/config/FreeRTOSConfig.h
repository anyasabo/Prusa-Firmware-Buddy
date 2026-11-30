
/*
 * FreeRTOS Kernel V10.5.1
 * Portion Copyright (C) 2017 Amazon.com, Inc. or its affiliates.  All Rights Reserved.
 * Portion Copyright (C) 2019 StMicroelectronics, Inc.  All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
 * FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * http://www.FreeRTOS.org
 * http://aws.amazon.com/freertos
 *
 * 1 tab == 4 spaces!
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/*-----------------------------------------------------------
 * Application specific definitions.
 *
 * These definitions should be adjusted for your particular hardware and
 * application requirements.
 *
 * These parameters and more are described within the 'configuration' section of the
 * FreeRTOS API documentation available on the FreeRTOS.org web site.
 *
 * See http://www.freertos.org/a00110.html
 *----------------------------------------------------------*/

/* Ensure definitions are only used by the compiler, and not by the assembler. */
#if defined(__ICCARM__) || defined(__ARMCC_VERSION) || defined(__GNUC__)
    #include <stdint.h>
    // FreeRTOS 11 includes this file outside of its extern "C" block. The kernel is C code.
    #ifdef __cplusplus
extern "C" {
    #endif
extern uint32_t SystemCoreClock;
    #ifdef __cplusplus
}
    #endif
#endif

/* Configuration for ARM_CM33_NTZ port */
#define configENABLE_TRUSTZONE 0
#define configENABLE_MPU       1
#define configENABLE_FPU       1

/* Clock configuration */
#define configUSE_16_BIT_TICKS 0
#define configCPU_CLOCK_HZ     (SystemCoreClock)
#define configTICK_RATE_HZ     ((TickType_t)1000)
// TEST ONLY (XBE-5, not for a release): start the tick 5 minutes before the 32-bit wrap, so that
// the 49.7-day wrap occurs 5 minutes after the boot of this puppy. FreeRTOS reads this value in
// tasks.c (xTickCount). 1000 ticks each second, thus 300000 ticks = 5 minutes.
#define configINITIAL_TICK_COUNT ((TickType_t)(0xFFFFFFFFUL - 300000UL))

#define configSUPPORT_DYNAMIC_ALLOCATION        0
#define configSUPPORT_STATIC_ALLOCATION         1
#define configMINIMAL_STACK_SIZE                32
#define configPROTECTED_KERNEL_OBJECT_POOL_SIZE 32
#define configUSE_PREEMPTION                    1
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_vTaskSuspend                    1

// Unprivileged tasks run kernel calls on this stack. An interrupt during a kernel call also pushes
// its exception frame here; in a task that used the FPU, that frame is 104 B. Thus the size must
// hold the deepest kernel call chain plus 108 B. The usable size is 8 B less than the buffer
// because of the alignment. The stack limit register catches an overflow, which halts the board.
#define configSYSTEM_CALL_STACK_SIZE 96

/* Cortex-M specific definitions. */
#define configPRIO_BITS      4
#define configMAX_PRIORITIES 7

/* The lowest interrupt priority that can be used in a call to a "set priority"
function. */
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY 15

/* The highest interrupt priority that can be used by any interrupt service
routine that makes calls to interrupt safe FreeRTOS API functions.  DO NOT CALL
INTERRUPT SAFE FREERTOS API FUNCTIONS FROM ANY INTERRUPT THAT HAS A HIGHER
PRIORITY THAN THIS! (higher priorities are lower numeric values. */
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 2

/* Interrupt priorities used by the kernel port layer itself.  These are generic
to all Cortex-M ports, and do not rely on any particular library functions. */
#define configKERNEL_INTERRUPT_PRIORITY (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
/* !!!! configMAX_SYSCALL_INTERRUPT_PRIORITY must not be set to zero !!!!
See http://www.FreeRTOS.org/RTOS-Cortex-M3-M4.html. */
#define configMAX_SYSCALL_INTERRUPT_PRIORITY (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

// FreeRTOS 11 includes this file outside of its extern "C" block. The kernel is C code.
#ifdef __cplusplus
extern "C" {
#endif
void hal_panic();
#ifdef __cplusplus
}
#endif
#define configASSERT(x)           \
    if ((x) == 0) {               \
        taskDISABLE_INTERRUPTS(); \
        hal_panic();              \
    }

#endif /* FREERTOS_CONFIG_H */
