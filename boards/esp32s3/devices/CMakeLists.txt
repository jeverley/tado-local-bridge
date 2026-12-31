# The devices' side of the board interface (include/devices.h), one of four by
# the project's configuration. The radio's code itself is shared with the IB01,
# in radio/ and common/.
set(root ${CMAKE_CURRENT_LIST_DIR}/../../..)
set(code ${root}/radio ${root}/common)
set(listener ${CMAKE_CURRENT_LIST_DIR}/../listener)
set(listener_srcs ${listener}/listener.c ${listener}/listen_queue.c ${listener}/core/listen.c
    ${listener}/core/log_ring.c)
set(variants ${CMAKE_CURRENT_LIST_DIR}/../variants)
set(sx126x ${root}/vendor/sx126x_driver/src)
if(CONFIG_BRIDGE_BOARD_HELTEC_V4)
    set(sx1262_board radio/bus.c radio/sx1262_pins.c ${listener}/listen_sx1262.c ${sx126x}/sx126x.c
        ${variants}/heltec_v4.c)
elseif(CONFIG_BRIDGE_BOARD_XIAO_SX1262)
    set(sx1262_board radio/bus.c radio/sx1262_pins.c ${listener}/listen_sx1262.c ${sx126x}/sx126x.c
        ${variants}/xiao_sx1262.c)
endif()
# What the IB01's build sets (cmake/CMakeLists.txt). This board only listens, but for the image with
# an SX1262 that may send.
set(sends 0)
set(channel 26)
if(CONFIG_BRIDGE_RADIO_SENDS)
    set(sends 1)
    set(channel ${CONFIG_BRIDGE_RADIO_CHANNEL})
endif()
if(CONFIG_BRIDGE_DEVICES_CC1101 OR CONFIG_BRIDGE_DEVICES_PRETEND_CHIP OR CONFIG_BRIDGE_RADIO_SENDS)
    set(radio 1)
    if(CONFIG_BRIDGE_RADIO_SENDS)
        set(chip sx1262 radio_sx1262)
    else()
        set(chip cc110l radio_bringup radio_cc110l_rx radio_cc110l_tx)
    endif()
    set(shared
        airtime anchor_err ccm cca ${chip} csl devlist extui freqoff icmp6 identity link
        lowpan mac msgq pair pair_found pair_led pair_remote radio radio_network
        radio_csl radio_devlist radio_pair radio_rx relay store txgate
        txkind txrules zone devices)
    list(TRANSFORM shared PREPEND ${root}/radio/)
    list(TRANSFORM shared APPEND .c)
    set(srcs ${shared} radio/start.c radio/board_identity.c radio/storage.c radio/storage_helper.c
        radio/support.c ${listener_srcs})
    if(CONFIG_BRIDGE_RADIO_SENDS)
        list(APPEND srcs ${sx1262_board})
    elseif(CONFIG_BRIDGE_DEVICES_CC1101)
        list(APPEND srcs radio/bus.c radio/cc1101.c ${listener}/listen_radio.c)
    else()
        list(APPEND srcs ${listener}/listen_radio.c)
        list(APPEND srcs radio/pretend_chip.c radio/pretend_network.c)
    endif()
    # This board's radio_pins.h and store_layout.h are in radio/ here. Of the framework's own
    # headers the shared code uses two.
    set(dirs radio shim ${listener} ${listener}/core ${code} ${root}/bridge ${root}/bridge/core)
    if(CONFIG_BRIDGE_DEVICES_PRETEND_CHIP)
        list(APPEND dirs ${root}/tests/host)
    elseif(CONFIG_BRIDGE_RADIO_SENDS)
        list(APPEND dirs ${variants} ${sx126x})
    endif()
    set(fragment LDFRAGMENTS radio/linker.lf)
elseif(CONFIG_BRIDGE_DEVICES_SX1262)
    # The listener alone, without the radio's task. What listens needs of the protocol is shared.
    set(radio 1)
    set(shared mac ccm lowpan pair sx1262 identity store txgate)
    list(TRANSFORM shared PREPEND ${root}/radio/)
    list(TRANSFORM shared APPEND .c)
    set(srcs no_radio.c no_pairing.c ${shared} radio/start_listener.c
        radio/board_identity.c radio/storage.c radio/support.c ${sx1262_board} ${listener_srcs})
    set(dirs radio shim ${variants} ${listener} ${listener}/core ${code} ${root}/bridge
        ${root}/bridge/core ${sx126x})
    set(fragment LDFRAGMENTS radio/linker.lf)
else()
    set(srcs pretend_devices.c no_pairing.c no_identity.c)
endif()

# WHOLE_ARCHIVE: the framework calls back into this component.
idf_component_register(SRCS ${srcs} INCLUDE_DIRS include PRIV_INCLUDE_DIRS ${dirs}
    PRIV_REQUIRES bridge esp_driver_gpio esp_hw_support esp_partition esp_ringbuf esp_system
        esp_timer hal mbedtls nvs_flash soc
    ${fragment} WHOLE_ARCHIVE)

if(radio)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        RADIO_TX_ALLOWED=${sends} RADIO_NET_CHANNEL=${channel} RADIO_PSA=1
        RADIO_FP_COALESCE=1 BRIDGE_MODEL=1 STATUS_PAGE=0 HOMEKIT=0 MATTER=0
        SERVER_MODE_TADO=0 SERVER_MODE_NONE=1)
    # Log lines that are cut on purpose; the IB01's build has no such warning.
    target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
endif()
