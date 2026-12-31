# Identity record provisioning tool (#21): plain gcc on the build machine,
# linked with the firmware's own radio/store.c. `make identity-tool` from the
# repository root, or `make -C tools/identity`. Output outside the source
# tree's tracked files: build/host-tools/identity.
CC      ?= gcc
ROOT    := ../..
# boards/ib01/ is for store_layout.h, which store.c reads.
CODE    := $(ROOT)/radio $(ROOT)/common $(ROOT)/boards/ib01
STORE   := $(ROOT)/radio/store.c
OUT     := $(ROOT)/build/host-tools

CFLAGS := -std=c11 -O1 -g -Wall -Wextra -Werror -Wundef -Wshadow -Wconversion \
          -Wno-sign-conversion $(addprefix -I,$(CODE)) -I$(ROOT)/vendor/mbedtls/include \
          -I$(ROOT)/tests/host -DMBEDTLS_CONFIG_FILE='"mbedtls_host_config.h"' \
          -DRADIO_TX_ALLOWED=0 -DRADIO_NET_CHANNEL=26
# The channel (radio/txgate.h, which radio/store.c includes) does not matter
# here: the tool writes the identity record only, never a network record.
# radio/store.c wipes with mbedtls_platform_zeroize(): mbedTLS is third-party
# code, built without our warning set (as in tests/host/Makefile).
MBEDTLS_CFLAGS := -std=c11 -O1 -g -I$(ROOT)/vendor/mbedtls/include -I$(ROOT)/tests/host \
          -DMBEDTLS_CONFIG_FILE='"mbedtls_host_config.h"'

.PHONY: all
all: $(OUT)/identity

$(OUT):
	mkdir -p $@

$(OUT)/identity-platform_util.o: $(ROOT)/vendor/mbedtls/library/platform_util.c Makefile | $(OUT)
	$(CC) $(MBEDTLS_CFLAGS) -c $< -o $@

$(OUT)/identity: identity.c $(STORE) $(wildcard $(addsuffix /*.h,$(CODE))) Makefile \
                 $(OUT)/identity-platform_util.o | $(OUT)
	$(CC) $(CFLAGS) identity.c $(STORE) $(OUT)/identity-platform_util.o -o $@
