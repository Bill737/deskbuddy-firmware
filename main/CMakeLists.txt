idf_component_register(SRCS "main.c" "display.c" "audio.c" "net.c"
                       INCLUDE_DIRS "."
                       REQUIRES driver esp_timer esp_wifi esp_event esp_netif nvs_flash esp_system esp-tls mbedtls)
