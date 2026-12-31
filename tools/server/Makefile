# Server record provisioning tool (#93): plain gcc on the build machine,
# linked with the firmware's own radio/store.c and protocols/server/server_records.c, as
# tools/identity/ is.
# `make server-tool` from the repository root, or `make -C tools/server`.
# Output outside the source tree's tracked files: build/host-tools/server-record.
CC      ?= gcc
ROOT    := ../..
# boards/ib01/ is for store_layout.h, which store.c reads.
CODE    := $(ROOT)/radio $(ROOT)/common $(ROOT)/protocols $(ROOT)/boards/ib01
STORE   := $(ROOT)/radio/store.c $(ROOT)/protocols/server/server_records.c
OUT     := $(ROOT)/build/host-tools

CFLAGS := -std=c11 -O1 -g -Wall -Wextra -Werror -Wundef -Wshadow -Wconversion \
          -Wno-sign-conversion $(addprefix -I,$(CODE)) -I$(ROOT)/vendor/mbedtls/include \
          -I$(ROOT)/tests/host -DMBEDTLS_CONFIG_FILE='"mbedtls_host_config.h"' \
          -DRADIO_TX_ALLOWED=0 -DRADIO_NET_CHANNEL=26
# The channel (radio/txgate.h, which radio/store.c includes) does not matter
# here: the tool writes the server record only, never a network record.
# radio/store.c wipes with mbedtls_platform_zeroize(): mbedTLS is third-party
# code, built without our warning set (as in tests/host/Makefile).
MBEDTLS_CFLAGS := -std=c11 -O1 -g -I$(ROOT)/vendor/mbedtls/include -I$(ROOT)/tests/host \
          -DMBEDTLS_CONFIG_FILE='"mbedtls_host_config.h"'

.PHONY: all
all: $(OUT)/server-record

$(OUT):
	mkdir -p $@

$(OUT)/server-platform_util.o: $(ROOT)/vendor/mbedtls/library/platform_util.c Makefile | $(OUT)
	$(CC) $(MBEDTLS_CFLAGS) -c $< -o $@

$(OUT)/server-record: server.c $(STORE) $(wildcard $(addsuffix /*.h,$(CODE)) $(ROOT)/protocols/server/*.h) Makefile \
                      $(OUT)/server-platform_util.o | $(OUT)
	$(CC) $(CFLAGS) server.c $(STORE) $(OUT)/server-platform_util.o -o $@
