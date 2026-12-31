#ifndef STORE_RECORD_H
#define STORE_RECORD_H

/* The parts of radio/store.c for a record that has a file of its own or is
 * larger than STORE_REC_PAYLOAD. They follow store.h, "Power-cut rules". */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Program src at addr in chunks that never cross a page, each read back. */
bool store_program_verified(uint32_t addr, const uint8_t *src, size_t n);
/* Erase the sector and check that all of it reads 0xFF. */
bool store_erase_verified(uint32_t sector);

/* Where a write goes, from what the two slots hold (va, sa: slot A valid,
 * its seq; vb, sb: slot B): the older or invalid slot, slot B on equal
 * seqs, so the newer valid one (slot A on equal seqs, the one
 * store_slot_load() and store_id_load() take) stays untouched. *newest:
 * the higher seq of the two, 0 if neither is valid. False if the seq space
 * is used up (never in practice). */
bool store_slot_pick(uint32_t  slot_a,
                     bool      va,
                     uint32_t  sa,
                     bool      vb,
                     uint32_t  sb,
                     uint32_t *target,
                     uint32_t *newest);

/* CRC-32 of the bytes before p (crc, the value store_crc32() gave for
 * them; 0 for none) and p: store_crc32(a || b) ==
 * store_crc32_more(store_crc32(a), b). */
uint32_t store_crc32_more(uint32_t crc, const uint8_t *p, size_t n);

/* Are all n bytes equal to v? */
bool store_all_are(const uint8_t *p, size_t n, uint8_t v);

#endif
