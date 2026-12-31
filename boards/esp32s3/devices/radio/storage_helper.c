/* Writing the radio's records while frames come in (storage.h;
 * docs/boards/esp32s3/sx1262-sending.md, "While the flash is written"). An erase takes tens of
 * milliseconds, and a device waits 1 ms for its answer. The IB01 does the same from inside its
 * flash driver (boards/ib01/radio_flash.c). */
#include "storage.h"

#include "radio_internal.h"
#include "watchdog.h"

#include "FreeRTOS.h"
#include "task.h"

#define STACK_BYTES 4096u
#define CORE        0 /* not the radio's */
#define STUCK_MS    5000u

static TaskHandle_t               helper;
static const struct storage_work *work;
static bool                       result, done; /* done: atomic, the last thing written */

static void help(void *arg) {
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        result = storage_do(work);
#if CONFIG_BRIDGE_DEVICES_PRETEND_CHIP
        vTaskDelay(
            pdMS_TO_TICKS(60)); /* as a real flash can take to erase; the emulator's does not */
#endif
        __atomic_store_n(&done, true, __ATOMIC_RELEASE);
        (void)xTaskNotify(radio_self, 0, eNoAction); /* it need not wait for its next look */
    }
}

/* The receiver's part of a pass of the radio's task (radio/radio.c). Not here: what may start a
 * transmission of its own, or write to the flash again. */
static void serve(TickType_t since) {
    uint32_t       bits   = 0;
    const uint32_t frames = radio_total.frames, acks = radio_total.ack_sent;
    (void)xTaskNotifyWait(0, UINT32_MAX, &bits, 1);
    if (xTaskGetTickCount() - since < pdMS_TO_TICKS(STUCK_MS)) {
        watchdog_checkin(WDG_RADIO); /* else the watchdog restarts the board */
    }
    bits |= pending_bits;
    pending_bits = 0;
    rx_service(bits);
    pending_bits |= bits & ~RX_SERVICE_BITS;
    COUNT(flash_serve);
    radio_minute.flash_frames += radio_total.frames - frames;
    radio_total.flash_frames += radio_total.frames - frames;
    radio_minute.flash_acks += radio_total.ack_sent - acks;
    radio_total.flash_acks += radio_total.ack_sent - acks;
    (void)txrules_on_air();
    if (!tx_watch()) {
        radio_reinit();
    }
}

bool storage_helper_do(const struct storage_work *w) {
    static bool serving;
    if (!radio_running || serving || xTaskGetCurrentTaskHandle() != radio_self) {
        return storage_do(w);
    }
    serving = true;
    work    = w;
    __atomic_store_n(&done, false, __ATOMIC_RELAXED);
    xTaskNotifyGive(helper);
    const TickType_t since = xTaskGetTickCount();
    while (!__atomic_load_n(&done, __ATOMIC_ACQUIRE)) {
        serve(since);
    }
    serving = false;
    return result;
}

void storage_helper_start(void) {
    /* Above the bridge's own task, so that nothing there makes a write longer. */
    const BaseType_t ok = xTaskCreatePinnedToCore(
        help, "radio_flash", STACK_BYTES, NULL, tskIDLE_PRIORITY + 2, &helper, CORE);
    configASSERT(ok == pdPASS);
    storage_way = storage_helper_do;
}
