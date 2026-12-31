set(common ${CMAKE_CURRENT_LIST_DIR}/../../../common)
set(home_network ${CMAKE_CURRENT_LIST_DIR}/../../../network)
# No local protocol is here yet (bridge/include/bridge_protocol.h).
set(protocols ${CMAKE_CURRENT_LIST_DIR}/../../../protocols)
set(srcs main.c settings.c setup_page.c wifi_form.c core.c model.c storage.c
    network.c time_client.c web_socket.c config_button.c press.c update.c factory_reset.c
    ${common}/button.c ${home_network}/coord_sntp.c ${protocols}/no_protocol.c)
if(CONFIG_BRIDGE_NETWORK_EMULATOR)
    list(APPEND srcs network_emulator.c)
else()
    list(APPEND srcs network_wifi.c)
endif()
if(CONFIG_BRIDGE_SCREEN)
    list(APPEND srcs screen.c screen_text.c)
endif()
# WHOLE_ARCHIVE: the framework calls back into this component, which the linker
# would otherwise have passed by then.
idf_component_register(SRCS ${srcs} PRIV_INCLUDE_DIRS . ../variants ${common} ${home_network}
    PRIV_REQUIRES bridge bootloader_support devices esp_driver_gpio esp_driver_i2c app_update esp_app_format esp_eth esp_event esp_http_server esp_lcd esp_netif
        esp_partition esp_timer esp_wifi lwip mbedtls nvs_flash
    WHOLE_ARCHIVE)
include(${CMAKE_CURRENT_LIST_DIR}/board_id.cmake)
target_compile_definitions(${COMPONENT_LIB} PRIVATE BOARD_ID="${board_id}")
