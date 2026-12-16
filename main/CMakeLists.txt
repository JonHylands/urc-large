idf_component_register(
    SRCS
        "main.cpp"
        "lvgl_port.cpp"
        "ui/theme.cpp"
        "ui/bringup_screen.cpp"
    INCLUDE_DIRS "."
    REQUIRES board lvgl esp_timer esp_lcd freertos log heap
)
