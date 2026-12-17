idf_component_register(
    SRCS
        "main.cpp"
        "lvgl_port.cpp"
        "storage.cpp"
        "devconsole.cpp"
        "robots.cpp"
        "ui/theme.cpp"
        "ui/images.cpp"
        "ui/backdrop.cpp"
        "ui/sprites.cpp"
        "ui/nav/window.cpp"
        "ui/nav/navigator.cpp"
        "ui/screens/admin_window.cpp"
        "ui/screens/card_window.cpp"
        "ui/screens/card_previews.cpp"
        "ui/screens/diagnostics_window.cpp"
        "ui/screens/robot_windows.cpp"
        "ui/screens/theme_window.cpp"
        "ui/screens/mission_windows.cpp"
        "ui/screens/mission_menu.cpp"
        "ui/screens/run_screens.cpp"
        "ui/screens/calibrate_run.cpp"
        "ui/info_overlay.cpp"
        "ui/control_overlay.cpp"
        "ui/screens/roz_run.cpp"
        "ui/screens/roz_sensors.cpp"
        "ui/screens/roz_servos.cpp"
        "ui/screens/roz_power.cpp"
        "ui/images/roz_topdown.c"
        "ui/images/roz_pose_core.c"
        "ui/images/roz_pose_head.c"
    INCLUDE_DIRS "."
    REQUIRES board comms lvgl esp_driver_usb_serial_jtag mbedtls esp_timer esp_lcd freertos log heap nvs_flash spiffs json vfs espressif__esp_jpeg
    EMBED_FILES
        "../assets/robots/crawler.jpg"
        "../assets/robots/pendu.jpg"
        "../assets/robots/roz.jpg"
        "../assets/robots/ttrobot.jpg"
)

# data/ (theme-*.json etc.) -> SPIFFS image for the "storage" partition,
# written by `idf.py flash`.
spiffs_create_partition_image(storage ../data FLASH_IN_PROJECT)
