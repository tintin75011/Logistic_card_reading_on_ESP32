idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES camera_service wifi_ap qr_reader web_server
    PRIV_REQUIRES nvs_flash
)