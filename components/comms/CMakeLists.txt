idf_component_register(
    SRCS "src/link.cpp" "src/missions.cpp"
    INCLUDE_DIRS "include"
    REQUIRES json
    PRIV_REQUIRES esp_wifi esp_netif esp_event esp_timer freertos log
)
