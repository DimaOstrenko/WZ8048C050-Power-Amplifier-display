idf_component_register(SRCS "WZ8048C050_PADisplay.c"
                    INCLUDE_DIRS "."
                    REQUIRES esp_lcd driver esp_timer freertos log esp_driver_gpio esp_driver_i2c)
