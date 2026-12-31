/* The radio's records written by a task on the other core (boards/esp32s3/devices/radio/
 * storage_helper.c): the radio's task takes frames meanwhile, and gets its result only when the
 * write is done. The two tasks are one thread here: the helper runs when the test says so. */
#include "FreeRTOS.h"
#include "task.h"

#include <setjmp.h>

#define pdPASS        pdTRUE
#define portMAX_DELAY ((TickType_t)~0u)
BaseType_t xTaskCreatePinnedToCore(void (*fn)(void *),
                                   const char   *name,
                                   uint32_t      bytes,
                                   void         *arg,
                                   unsigned      prio,
                                   TaskHandle_t *task,
                                   int           core);
#include "../../boards/esp32s3/devices/radio/storage_helper.c"

#include "test.h"

static struct shim_task {
    int unused;
} radio, bridge, other;
TaskHandle_t    radio_self = &radio;
struct counters radio_minute, radio_total;
uint32_t        pending_bits;
bool            radio_running;

static TaskHandle_t               now = &radio;
static void                      *helper_code;
static jmp_buf                    helper_sleeps;
static bool                       given, answer = true, well = true, nests;
static unsigned                   passes, written, checkins, reinits, waits;
static uint32_t                   comes, seen_bits;
static const struct storage_work *last;
bool (*storage_way)(const struct storage_work *w) = storage_do;

bool storage_do(const struct storage_work *w) {
    written++;
    last = w;
    return answer;
}
BaseType_t xTaskCreatePinnedToCore(void (*fn)(void *),
                                   const char   *name,
                                   uint32_t      bytes,
                                   void         *arg,
                                   unsigned      prio,
                                   TaskHandle_t *task,
                                   int           core) {
    CHECK_EQ(core, 0);
    helper_code = (void *)fn;
    *task       = &other;
    return pdPASS;
}
TaskHandle_t xTaskGetCurrentTaskHandle(void) {
    return now;
}
BaseType_t xTaskNotifyGive(TaskHandle_t t) {
    CHECK(t == &other);
    given = true;
    return pdTRUE;
}
BaseType_t xTaskNotify(TaskHandle_t t, uint32_t bits, eNotifyAction how) {
    CHECK(t == &radio && how == eNoAction);
    return pdTRUE;
}
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t ticks) {
    if (!given) {
        longjmp(helper_sleeps, 1);
    }
    given = false;
    return 1;
}
/* The write takes this many waits of the radio's task. */
#define WRITE_TAKES 5u
static TickType_t clock_ms;
static unsigned   step_ms = 1;
TickType_t        xTaskGetTickCount(void) {
    return clock_ms;
}
BaseType_t xTaskNotifyWait(uint32_t on_entry, uint32_t on_exit, uint32_t *bits, TickType_t ticks) {
    CHECK_EQ(ticks, 1);
    CHECK_EQ(on_entry, 0);
    *bits = comes;
    clock_ms += step_ms;
    comes = 0;
    if (++waits == WRITE_TAKES && setjmp(helper_sleeps) == 0) {
        ((void (*)(void *))helper_code)(NULL);
    }
    return pdTRUE;
}
void watchdog_checkin(enum wdg_task t) {
    checkins += t == WDG_RADIO;
}
void rx_service(uint32_t bits) {
    CHECK_EQ(written, waits >= WRITE_TAKES); /* while it is written */
    passes++;
    seen_bits |= bits;
    radio_total.frames++;
    radio_total.ack_sent++;
    if (nests) { /* is not to wait for itself */
        nests                       = false;
        const struct storage_work w = {.addr = 5};
        CHECK(storage_helper_do(&w));
        CHECK(last == &w);
        written--;
    }
}
bool txrules_on_air(void) {
    return false;
}
bool tx_watch(void) {
    return well;
}
void radio_reinit(void) {
    reinits++;
    well = true;
}

static bool write_one(const struct storage_work *w) {
    passes = written = waits = 0;
    last                     = NULL;
    const bool ok            = storage_way(w);
    CHECK_EQ(written, 1);
    CHECK(last == w);
    return ok;
}

int main(void) {
    const struct storage_work w = {.addr = 4096, .n = 4096};
    CHECK(write_one(&w)); /* the helper is not there yet */
    storage_helper_start();
    CHECK(write_one(&w)); /* the radio does not run yet */
    CHECK_EQ(passes, 0);
    radio_running = true;
    now           = &bridge; /* another task's own write */
    CHECK(write_one(&w));
    CHECK_EQ(passes, 0);

    now          = &radio;
    comes        = NOTE_GDO0 | NOTE_PAIR;
    pending_bits = 0;
    CHECK(write_one(&w));
    CHECK_EQ(passes, WRITE_TAKES);
    CHECK_EQ(checkins, WRITE_TAKES);
    CHECK((seen_bits & NOTE_GDO0) != 0);
    CHECK_EQ(pending_bits, NOTE_PAIR); /* for the loop, later */
    CHECK_EQ(radio_total.flash_serve, WRITE_TAKES);
    CHECK_EQ(radio_total.flash_frames, WRITE_TAKES);
    CHECK_EQ(radio_total.flash_acks, WRITE_TAKES);
    CHECK_EQ(radio_minute.flash_acks, WRITE_TAKES);

    answer = false; /* as it says */
    CHECK(!write_one(&w));
    answer = true;
    CHECK(write_one(&w));

    well = false; /* the radio is looked after */
    CHECK(write_one(&w));
    CHECK_EQ(reinits, 1);

    /* A write that does not end: the watchdog is no longer told that all is well. */
    step_ms  = 2000;
    checkins = 0;
    CHECK(write_one(&w));
    CHECK_EQ(checkins, 2);
    step_ms = 1;

    nests = true;
    CHECK(write_one(&w));
    CHECK_EQ(passes, WRITE_TAKES);
    return TEST_REPORT("test_storage_helper");
}
