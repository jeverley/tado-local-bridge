#ifndef STORAGE_H
#define STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The identity's sectors can be written while this is on (identity_make()). */
void storage_identity_allow(bool on);

/* One write of the radio's records, or the erase of a unit (src NULL). */
struct storage_work {
    uint32_t       addr;
    const uint8_t *src;
    size_t         n;
};
bool storage_do(const struct storage_work *w);

/* storage_helper.c, where the radio's task runs. From the start on, a task on the other core does
 * what the radio's task has to write, and the radio's task takes frames and answers them until it
 * is done. */
void storage_helper_start(void);
/* Has storage_do() done, by the helper if it is the radio's task that asks and its radio runs. */
bool storage_helper_do(const struct storage_work *w);
/* How storage.c does its work: storage_do(), until the helper starts. */
extern bool (*storage_way)(const struct storage_work *w);

#endif
