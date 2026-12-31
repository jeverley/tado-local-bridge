# What the ESPHome component (../../components/tado) shares with the ESP32-S3's own firmware:
# storage, the config page's socket and the pretend devices. The rest of the board interface is in
# the ESPHome component, as it needs ESPHome.
set(root ${CMAKE_CURRENT_LIST_DIR}/../../..)
set(board ${root}/boards/esp32s3)
# WHOLE_ARCHIVE: the framework calls back into this component.
idf_component_register(
    SRCS ${board}/main/model.c ${board}/main/storage.c ${board}/main/web_socket.c
        ${board}/devices/pretend_devices.c ${board}/devices/no_pairing.c
        ${board}/devices/no_identity.c ${root}/protocols/no_protocol.c
    INCLUDE_DIRS ${board}/devices/include
    PRIV_INCLUDE_DIRS ${board}/main ${root}/common
    PRIV_REQUIRES bridge esp_event esp_netif esp_partition lwip mbedtls
    WHOLE_ARCHIVE)
target_compile_definitions(${COMPONENT_LIB} PRIVATE PRETEND_DEVICES_ANSWER=1)
# The same for the ESPHome component's board.cpp, which is in ESPHome's own library: one name brings
# in all of that file.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u board_info_get")
