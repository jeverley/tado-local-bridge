#ifndef STORE_LAYOUT_H
#define STORE_LAYOUT_H

/* Where the radio's records are in the partition "radio" (partitions.csv), for
 * radio/store.c. Every record has two sectors of 4 KB, one after the other. A
 * change here loses what a board has stored: its network and its devices. */
#define STORE_AT_ID      0x0000u /* identity */
#define STORE_AT_NET     0x2000u /* network */
#define STORE_AT_CTR     0x4000u /* counter log */
#define STORE_AT_DEVLIST 0x6000u /* device list */
#define STORE_AT_END     0x8000u

#endif
