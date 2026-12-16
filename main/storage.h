// The "storage" flash partition, mounted as SPIFFS at /data. Its contents are
// built from the repo's data/ folder and written by `idf.py flash`.
#pragma once

#include "esp_err.h"

namespace storage {

inline constexpr const char* kBasePath = "/data";

esp_err_t mount();

}  // namespace storage
