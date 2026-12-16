#include "ui/theme.h"

#include <dirent.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "cJSON.h"
#include "esp_log.h"
#include "nvs.h"

namespace ui {

namespace {

constexpr const char* TAG = "theme";
constexpr const char* kNvsNamespace = "urc";
constexpr const char* kNvsKey = "theme";
constexpr const char* kPrefix = "theme-";
constexpr const char* kSuffix = ".json";
constexpr size_t kMaxFileBytes = 4096;

// Used when no theme files load, and for any colour a file leaves out.
Theme builtin_dark() {
    Theme t;
    t.id = "modern_dark";
    t.label = "MODERN DARK";
    t.dark = true;
    t.palette = Palette{
        lv_color_make(0, 0, 0),        // background
        lv_color_make(255, 235, 59),   // title
        lv_color_make(0, 188, 212),    // label
        lv_color_make(76, 175, 80),    // good
        lv_color_make(255, 193, 7),    // warning
        lv_color_make(244, 67, 54),    // alert
        lv_color_make(96, 125, 139),   // button
        lv_color_make(96, 125, 139),   // list
        lv_color_make(0, 150, 136),    // scroll
    };
    return t;
}

std::vector<Theme> s_themes;
size_t s_current = 0;

bool ends_with(const std::string& s, const char* suffix) {
    const size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

bool read_color(const cJSON* colors, const char* key, lv_color_t& out) {
    const cJSON* c = cJSON_GetObjectItemCaseSensitive(colors, key);
    if (!cJSON_IsArray(c) || cJSON_GetArraySize(c) != 3) return false;
    int rgb[3];
    for (int i = 0; i < 3; ++i) {
        const cJSON* v = cJSON_GetArrayItem(c, i);
        if (!cJSON_IsNumber(v)) return false;
        rgb[i] = std::clamp(v->valueint, 0, 255);
    }
    out = lv_color_make(rgb[0], rgb[1], rgb[2]);
    return true;
}

std::string make_label(std::string name) {
    for (char& ch : name) ch = ch == '_' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return name;
}

bool load_file(const std::string& path, const std::string& id, Theme& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::unique_ptr<char[]> buf(new char[kMaxFileBytes + 1]);
    const size_t n = std::fread(buf.get(), 1, kMaxFileBytes, f);
    std::fclose(f);
    buf[n] = '\0';

    cJSON* root = cJSON_Parse(buf.get());
    if (!root) {
        ESP_LOGW(TAG, "%s: invalid JSON near \"%.20s\"", path.c_str(), cJSON_GetErrorPtr() ? cJSON_GetErrorPtr() : "");
        return false;
    }
    const cJSON* colors = cJSON_GetObjectItemCaseSensitive(root, "colors");
    if (!cJSON_IsObject(colors)) {
        ESP_LOGW(TAG, "%s: no \"colors\" object", path.c_str());
        cJSON_Delete(root);
        return false;
    }

    out = builtin_dark();
    out.id = id;
    const cJSON* name = cJSON_GetObjectItemCaseSensitive(root, "name");
    out.label = make_label(cJSON_IsString(name) ? name->valuestring : id);

    struct Role {
        const char* key;
        lv_color_t Palette::*field;
    };
    static constexpr Role kRoles[] = {
        {"background", &Palette::background}, {"title", &Palette::title},
        {"label", &Palette::label},           {"good_label", &Palette::good},
        {"warning_label", &Palette::warning}, {"alert_label", &Palette::alert},
        {"button", &Palette::button},         {"list", &Palette::list},
        {"scroll", &Palette::scroll},
    };
    for (const Role& r : kRoles) {
        if (!read_color(colors, r.key, out.palette.*r.field)) {
            ESP_LOGW(TAG, "%s: \"%s\" missing or not [r,g,b]; using default", path.c_str(), r.key);
        }
    }

    const cJSON* dark = cJSON_GetObjectItemCaseSensitive(root, "dark");
    if (cJSON_IsBool(dark)) {
        out.dark = cJSON_IsTrue(dark);
    } else {
        const lv_color_t bg = out.palette.background;
        out.dark = (bg.red * 299 + bg.green * 587 + bg.blue * 114) / 1000 < 128;
    }
    cJSON_Delete(root);
    return true;
}

void apply_lvgl_base_theme() {
    const Theme& t = s_themes[s_current];
    lv_display_t* disp = lv_display_get_default();
    lv_theme_t* th = lv_theme_default_init(disp, t.palette.scroll, t.palette.button, t.dark, LV_FONT_DEFAULT);
    lv_display_set_theme(disp, th);
}

void save() {
    nvs_handle_t h;
    if (nvs_open(kNvsNamespace, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "can't open NVS; theme not saved");
        return;
    }
    nvs_set_str(h, kNvsKey, s_themes[s_current].id.c_str());
    nvs_commit(h);
    nvs_close(h);
}

}  // namespace

size_t theme_count() { return s_themes.size(); }
const Theme& theme(size_t index) { return s_themes[index]; }
const Theme& current_theme() { return s_themes[s_current]; }

const Palette& palette() {
    static const Theme fallback = builtin_dark();
    return s_themes.empty() ? fallback.palette : s_themes[s_current].palette;
}

void load_themes(const char* dir) {
    s_themes.clear();
    if (DIR* d = opendir(dir)) {
        while (const dirent* e = readdir(d)) {
            const std::string file = e->d_name;
            if (file.rfind(kPrefix, 0) != 0 || !ends_with(file, kSuffix)) continue;
            const std::string id = file.substr(std::strlen(kPrefix), file.size() - std::strlen(kPrefix) - std::strlen(kSuffix));
            Theme t;
            if (load_file(std::string(dir) + "/" + file, id, t)) {
                ESP_LOGI(TAG, "loaded %s (%s)", file.c_str(), t.dark ? "dark" : "light");
                s_themes.push_back(std::move(t));
            }
        }
        closedir(d);
    } else {
        ESP_LOGW(TAG, "can't open %s", dir);
    }
    if (s_themes.empty()) {
        ESP_LOGW(TAG, "no theme files; using built-in modern_dark");
        s_themes.push_back(builtin_dark());
    }
    std::sort(s_themes.begin(), s_themes.end(), [](const Theme& a, const Theme& b) { return a.id < b.id; });

    // Restore the saved choice; default to modern_dark, else the first theme.
    std::string wanted = "modern_dark";
    nvs_handle_t h;
    if (nvs_open(kNvsNamespace, NVS_READONLY, &h) == ESP_OK) {
        char id[64];
        size_t len = sizeof(id);
        if (nvs_get_str(h, kNvsKey, id, &len) == ESP_OK) wanted = id;
        nvs_close(h);
    }
    s_current = 0;
    for (size_t i = 0; i < s_themes.size(); ++i) {
        if (s_themes[i].id == wanted) s_current = i;
    }
    ESP_LOGI(TAG, "%u theme(s); using %s", unsigned(s_themes.size()), s_themes[s_current].id.c_str());
    apply_lvgl_base_theme();
}

void set_theme(size_t index) {
    if (index >= s_themes.size() || index == s_current) return;
    s_current = index;
    ESP_LOGI(TAG, "switching to %s", s_themes[s_current].id.c_str());
    apply_lvgl_base_theme();
    save();
}

}  // namespace ui
