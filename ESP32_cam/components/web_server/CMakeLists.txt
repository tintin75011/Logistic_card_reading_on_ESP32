idf_component_register(
    SRCS "web_server.c" "handlers_stream.c" "handlers_api.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_http_server
    PRIV_REQUIRES camera_service qr_reader esp_wifi esp_timer lwip heap log freertos
    EMBED_FILES "www/index.html"
)