idf_component_register(
    SRCS "app_main.cpp"
         "board.cpp"
         "device.cpp"
         "display.cpp"
         "requests.cpp"
         "rtc_ds3231.cpp"
         "serial_link.cpp"
         "store.cpp"
         "timekeeper.cpp"
         "trusted_keys.cpp"
         "ui.cpp"
         "fonts/cf_font_16.c"
         "fonts/cf_font_20.c"
         "fonts/cf_font_28.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES cf_core
                  bootloader_support
                  esp_app_format
                  esp_driver_i2c
                  esp_driver_spi
                  esp_driver_uart
                  esp_hw_support
                  esp_lcd
                  esp_timer
                  nvs_flash)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
