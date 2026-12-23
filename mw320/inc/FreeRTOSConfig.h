/* FreeRTOS on the 88MW300. The closed libraries of the SDK were built for 1000
 * ticks per second, 7 priorities and the features switched on here. */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>
#include <stddef.h>

int board_cpu_freq();
extern void dgw_assert(const char *file, int line);

#define configCPU_CLOCK_HZ			(board_cpu_freq())
#define configTICK_RATE_HZ			1000
#define configUSE_16_BIT_TICKS			0
#define configMAX_PRIORITIES			7
#define configMINIMAL_STACK_SIZE		((unsigned short)256)
#define configMAX_TASK_NAME_LEN			16
#define configUSE_PREEMPTION			1
#define configIDLE_SHOULD_YIELD			1
#define configUSE_IDLE_HOOK			0
#define configUSE_TICK_HOOK			0
#define configUSE_MALLOC_FAILED_HOOK		0
#define configCHECK_FOR_STACK_OVERFLOW		2
#define configUSE_TRACE_FACILITY		1
#define configUSE_STATS_FORMATTING_FUNCTIONS	0
#define configGENERATE_RUN_TIME_STATS		0
#define configUSE_MUTEXES			1
#define configUSE_RECURSIVE_MUTEXES		1
#define configUSE_COUNTING_SEMAPHORES		1
#define configUSE_TASK_NOTIFICATIONS		1
#define configSUPPORT_DYNAMIC_ALLOCATION	1
#define configSUPPORT_STATIC_ALLOCATION		0
#define configUSE_CO_ROUTINES			0
#define configENABLE_BACKWARD_COMPATIBILITY	1

#define configUSE_TIMERS			1
#define configTIMER_TASK_PRIORITY		(configMAX_PRIORITIES - 1)
#define configTIMER_QUEUE_LENGTH		10
#define configTIMER_TASK_STACK_DEPTH		512

#define INCLUDE_vTaskPrioritySet		1
#define INCLUDE_uxTaskPriorityGet		1
#define INCLUDE_vTaskDelete			1
#define INCLUDE_vTaskSuspend			1
#define INCLUDE_vTaskDelayUntil			1
#define INCLUDE_vTaskDelay			1
#define INCLUDE_uxTaskGetStackHighWaterMark	1
#define INCLUDE_xTaskGetCurrentTaskHandle	1
#define INCLUDE_xTaskGetSchedulerState		1
#define INCLUDE_xTimerPendFunctionCall		1
#define INCLUDE_pcTaskGetTaskName		1

/* No configPRIO_BITS: the headers of the SDK say that the chip has 4 bits for the
 * priority of an interrupt, but nobody has measured it (start.c does). FreeRTOS counts them
 * itself and would stop at once if they were not as many. These values are right
 * with 3 and with 4 bits. */
#define configKERNEL_INTERRUPT_PRIORITY		0xf0
#define configMAX_SYSCALL_INTERRUPT_PRIORITY	0xa0

#define configASSERT(x) do { if (!(x)) dgw_assert(__FILE__, __LINE__); } while (0)

#define vPortSVCHandler		SVC_IRQHandler
#define xPortPendSVHandler	PendSV_IRQHandler
#define xPortSysTickHandler	SysTick_IRQHandler

#endif
