#ifndef STORE_LAYOUT_H
#define STORE_LAYOUT_H

/* Where the records are in the IB01's external flash (boards/ib01/flash_layout.h), for
 * radio/store.c and protocols/server/server_records.c. Each board that has the records
 * has a header of this name. Every record has two sectors, one after the other. */
#include "flash_layout.h"

#define STORE_AT_ID      FLASH_ID_A      /* identity */
#define STORE_AT_NET     FLASH_NET_A     /* network */
#define STORE_AT_CTR     FLASH_CTR_A     /* counter log */
#define STORE_AT_DEVLIST FLASH_DEVLIST_A /* device list */
#define STORE_AT_ETAG    FLASH_ETAG_A    /* a server's: the ETag of its last config */
#define STORE_AT_SRV     FLASH_SRV_A     /* a server's: address and certificate */

#endif
