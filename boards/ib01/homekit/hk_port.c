/* The ADK run loop's ports on the bridge: FreeRTOS for time, locks and
 * wake-ups. The bridge framework's own are in boards/ib01/board/model.c. */
#include "hk_runloop.h"

#include "board_system.h"

#include "FreeRTOS.h"
#include "task.h"

uint32_t hk_runloop_port_ms(void) {
    _Static_assert(configTICK_RATE_HZ == 1000, "the tick is the millisecond");
    return (uint32_t)xTaskGetTickCount();
}

/* A short critical section around the run loop's queue (both tasks). */
void hk_runloop_port_lock(void) {
    taskENTER_CRITICAL();
}

void hk_runloop_port_unlock(void) {
    taskEXIT_CRITICAL();
}

void hk_runloop_port_wake(void) {
    board_wake();
}
