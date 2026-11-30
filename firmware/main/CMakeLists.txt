idf_component_register(
    SRCS "main.c" "acquisition.c" "usb_link.c" "can_link.c"
    INCLUDE_DIRS "."
    REQUIRES vib_sensors vib_protocol vib_edge nvs_flash esp_driver_twai esp_driver_gpio esp_driver_uart esp_timer
)
