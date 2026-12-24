# Optional module: saved Wi-Fi networks, editable over the serial console.
# Needs the filesystem, serial_console and http_server modules.

add_library(wifi_settings
    ${CMAKE_CURRENT_LIST_DIR}/wifi_settings.c
)

target_link_libraries(wifi_settings
    pico_stdlib
    filesystem
    serial_console
    http_server
)

target_link_libraries(${PROJECT_NAME} PUBLIC
    wifi_settings
)
