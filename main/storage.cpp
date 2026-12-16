#include "storage.h"

#include <cstring>

#include "esp_log.h"
#include "esp_spiffs.h"

namespace storage {

namespace {
constexpr const char* TAG = "storage";
}

esp_err_t mount() {
    esp_vfs_spiffs_conf_t conf;
    std::memset(&conf, 0, sizeof(conf));
    conf.base_path = kBasePath;
    conf.partition_label = "storage";
    conf.max_files = 8;
    conf.format_if_mount_failed = false;  // never silently wipe user files
    esp_err_t err = esp_vfs_spiffs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mount failed: %s", esp_err_to_name(err));
        return err;
    }
    size_t total = 0, used = 0;
    esp_spiffs_info("storage", &total, &used);
    ESP_LOGI(TAG, "mounted %s: %u KB used of %u KB", kBasePath, unsigned(used / 1024), unsigned(total / 1024));
    return ESP_OK;
}

}  // namespace storage
