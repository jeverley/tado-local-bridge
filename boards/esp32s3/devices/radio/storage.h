#ifndef STORAGE_H
#define STORAGE_H

#include <stdbool.h>

/* The identity's sectors can be written while this is on (identity_make()). */
void storage_identity_allow(bool on);

#endif
