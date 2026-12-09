idf_component_register(
    SRCS "qr_reader.c"
    INCLUDE_DIRS "include"
    REQUIRES camera_service
    PRIV_REQUIRES espressif__quirc espressif__esp_jpeg esp_timer heap log freertos
)
