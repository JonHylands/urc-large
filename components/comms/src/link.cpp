#include "comms/link.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace comms {

namespace {

constexpr const char* TAG = "link";
// Room for a 16-fragment message plus the telemetry around it.
constexpr int kQueueDepth = 32;

struct RxPacket {
    Mac mac;
    int rssi;
    int len;
    char data[ESP_NOW_MAX_DATA_LEN + 1];
};

QueueHandle_t s_rx = nullptr;
volatile uint32_t s_dropped = 0;
volatile uint32_t s_tx_ok = 0;
volatile uint32_t s_tx_fail = 0;

// WiFi task context: delivery report for each unicast send (MAC-level ack).
void on_sent(const esp_now_send_info_t* info, esp_now_send_status_t status) {
    if (status == ESP_NOW_SEND_SUCCESS) {
        s_tx_ok = s_tx_ok + 1;
    } else {
        s_tx_fail = s_tx_fail + 1;
    }
}

// WiFi task context: copy and hand off, nothing else.
void on_recv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    if (!s_rx || len <= 0 || len > ESP_NOW_MAX_DATA_LEN) return;
    RxPacket p;
    std::memcpy(p.mac.data(), info->src_addr, 6);
    p.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
    p.len = len;
    std::memcpy(p.data, data, len);
    p.data[len] = '\0';
    if (xQueueSend(s_rx, &p, 0) != pdTRUE) s_dropped = s_dropped + 1;
}

bool get_number(const cJSON* obj, const char* key, float& out) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsNumber(v)) return false;
    out = static_cast<float>(v->valuedouble);
    return true;
}

bool get_int(const cJSON* obj, const char* key, int& out) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsNumber(v)) {
        out = v->valueint;
        return true;
    }
    if (cJSON_IsBool(v)) {
        out = cJSON_IsTrue(v) ? 1 : 0;
        return true;
    }
    return false;
}

bool get_point(const cJSON* obj, const char* key, float& x, float& y) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) < 2) return false;
    const cJSON* a = cJSON_GetArrayItem(v, 0);
    const cJSON* b = cJSON_GetArrayItem(v, 1);
    if (!cJSON_IsNumber(a) || !cJSON_IsNumber(b)) return false;
    x = static_cast<float>(a->valuedouble);
    y = static_cast<float>(b->valuedouble);
    return true;
}

bool get_string(const cJSON* obj, const char* key, std::string& out) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(v)) {
        out = v->valuestring;
        return true;
    }
    if (cJSON_IsNumber(v)) {  // e.g. a cone named 1
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%g", v->valuedouble);
        out = buf;
        return true;
    }
    return false;
}

}  // namespace

std::string to_string(const Mac& m) {
    char buf[18];
    std::snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    return buf;
}

bool is_zero(const Mac& m) {
    for (uint8_t b : m)
        if (b) return false;
    return true;
}

// ---------------------------------------------------------------------------
// Robot
// ---------------------------------------------------------------------------

int64_t Robot::ms_since_heard() const {
    if (!last_rx_us_) return -1;
    return (esp_timer_get_time() - last_rx_us_) / 1000;
}

bool Robot::online(int64_t within_ms) const {
    const int64_t ms = ms_since_heard();
    return ms >= 0 && ms <= within_ms;
}

bool Robot::in_mission() const {
    const int64_t now = esp_timer_get_time();
    if (telemetry_us_ && now - telemetry_us_ < 2'000'000) return true;
    return busy_us_ && now - busy_us_ < 15'000'000;
}

Robot::Control Robot::control() const {
    // Not heard for 6 s: the answer is stale (a robot that stopped, or never says).
    if (!control_us_ || esp_timer_get_time() - control_us_ > 6'000'000) return Control::Unknown;
    return control_mine_ ? Control::Mine : Control::Other;
}

void Robot::request_control() {
    cJSON* extra = cJSON_CreateObject();
    cJSON_AddStringToObject(extra, "name", Link::get().own_name().c_str());
    if (send_type("CONTROL-REQUEST", extra)) control_asking_ = true;
}

void Robot::answer_control(bool allow) {
    if (request_urc_.empty()) return;
    cJSON* extra = cJSON_CreateObject();
    cJSON_AddStringToObject(extra, "for", request_urc_.c_str());
    cJSON_AddBoolToObject(extra, "allow", allow);
    send_type("CONTROL-ANSWER", extra);
    request_urc_.clear();
}

bool Robot::send(const cJSON* packet) {
    if (!configured()) return false;
    char* text = cJSON_PrintUnformatted(packet);
    if (!text) return false;
    const bool ok = Link::get().send_raw(mac_, text);
    ESP_LOGI(TAG, "-> %s %.200s%s (%u bytes)%s", name_.c_str(), text, std::strlen(text) > 200 ? "..." : "",
             unsigned(std::strlen(text)), ok ? "" : "  (FAILED)");
    cJSON_free(text);
    return ok;
}

bool Robot::send_type(const char* type, cJSON* extra) {
    // Ending a mission: its last telemetry no longer means one is running.
    if (std::strcmp(type, "MISSION-ENDED") == 0) telemetry_us_ = busy_us_ = 0;
    // "type" first, as the old URC sent it, then any extra fields (moved over).
    cJSON* obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "type", type);
    if (extra) {
        while (extra->child) {
            cJSON* item = cJSON_DetachItemViaPointer(extra, extra->child);
            cJSON_AddItemToObject(obj, item->string, item);
        }
        cJSON_Delete(extra);
    }
    const bool ok = send(obj);
    cJSON_Delete(obj);
    return ok;
}

void Robot::request_categories() {
    if (send_type("MISSION-CATEGORIES")) missions_.asked(esp_timer_get_time());
}

void Robot::request_missions(const std::string& category) {
    cJSON* extra = cJSON_CreateObject();
    cJSON_AddStringToObject(extra, "cat", category.c_str());
    if (send_type("MISSION-LIST", extra)) missions_.asked(category, esp_timer_get_time());
}

void Robot::apply(const cJSON* p, int rssi) {
    last_rx_us_ = esp_timer_get_time();
    rssi_ = rssi;
    ++packets_;
    if (const cJSON* type = cJSON_GetObjectItemCaseSensitive(p, "type"); cJSON_IsString(type)) {
        if (missions_.apply(p, type->valuestring)) return;
        if (std::strcmp(type->valuestring, "busy") == 0) {
            busy_us_ = esp_timer_get_time();
            busy_mission_.clear();
            get_string(p, "mission", busy_mission_);
            return;
        }
        if (std::strcmp(type->valuestring, "sensors") == 0) busy_us_ = 0;  // serving the screens again
        if (std::strcmp(type->valuestring, "control") == 0) {
            control_us_ = esp_timer_get_time();
            const cJSON* you = cJSON_GetObjectItemCaseSensitive(p, "you");
            control_mine_ = cJSON_IsTrue(you);
            get_string(p, "by", control_by_);
            const bool asking = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "asking"));
            if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "denied"))) ++control_denied_;
            control_asking_ = asking || (control_asking_ && !control_mine_ && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "denied")));
            return;
        }
        if (std::strcmp(type->valuestring, "control-request") == 0) {
            request_urc_.clear();
            request_name_.clear();
            get_string(p, "urc", request_urc_);
            get_string(p, "name", request_name_);
            if (request_name_.empty()) request_name_ = request_urc_;
            if (!request_urc_.empty()) ++request_seq_;
            return;
        }
        if (std::strcmp(type->valuestring, "calib") == 0) {
            calib_.active = true;
            ++calib_.seq;
            get_int(p, "p", calib_.progress);
            get_int(p, "q", calib_.quality);
            get_string(p, "msg", calib_.msg);
            int b;
            if (get_int(p, "ready", b)) calib_.ready = b != 0;
            if (get_int(p, "saved", b)) calib_.saved = b != 0;
            return;
        }
    }
    if (!cJSON_IsString(cJSON_GetObjectItemCaseSensitive(p, "type"))) telemetry_us_ = esp_timer_get_time();
    t_.has_volts |= get_number(p, "rv", t_.volts);
    t_.has_heading |= get_number(p, "heading", t_.heading);
    t_.has_pos |= get_point(p, "pos", t_.x, t_.y);
    t_.has_target |= get_point(p, "t_pos", t_.tx, t_.ty);
    get_string(p, "t_name", t_.target_name);
    get_string(p, "nav", t_.nav);
    get_string(p, "state", t_.state);
    if (const cJSON* o = cJSON_GetObjectItemCaseSensitive(p, "obstacle"); cJSON_IsString(o)) {
        t_.obstacle = o->valuestring;
        t_.has_obstacle = true;
    } else if (int n; get_int(p, "obstacle", n)) {
        t_.obstacle = std::to_string(n);
        t_.has_obstacle = true;
    }
    if (get_int(p, "gps_sc", t_.gps_sats)) t_.has_gps = true;
    if (get_int(p, "gps_sf", t_.gps_fix)) t_.has_gps = true;
    if (const cJSON* r = cJSON_GetObjectItemCaseSensitive(p, "rng"); cJSON_IsArray(r) && cJSON_GetArraySize(r) >= 5) {
        bool ok = true;
        float v[5];
        for (int i = 0; i < 5 && ok; ++i) {
            const cJSON* e = cJSON_GetArrayItem(r, i);
            ok = cJSON_IsNumber(e);
            if (ok) v[i] = static_cast<float>(e->valuedouble);
        }
        if (ok) {
            std::copy(v, v + 5, t_.ranges);
            t_.has_ranges = true;
        }
    }
    t_.has_attitude |= get_point(p, "att", t_.pitch, t_.roll);
    float hid;
    if (get_point(p, "ht", t_.hottest_c, hid)) {
        t_.has_hottest = true;
        t_.hottest_id = static_cast<int>(hid);
    }
    get_string(p, "ps", t_.power);
    t_.has_loop |= get_number(p, "lt", t_.loop_ms);
    float pp, pi, pd;
    if (get_number(p, "pid_p", pp) && get_number(p, "pid_i", pi) && get_number(p, "pid_d", pd)) {
        t_.has_pid = true;
        t_.pid_p = pp;
        t_.pid_i = pi;
        t_.pid_d = pd;
    }
}

// ---------------------------------------------------------------------------
// Link
// ---------------------------------------------------------------------------

Link& Link::get() {
    static Link l;
    return l;
}

esp_err_t Link::start(uint8_t channel) {
    if (started_) return ESP_OK;
    s_rx = xQueueCreate(kQueueDepth, sizeof(RxPacket));
    if (!s_rx) return ESP_ERR_NO_MEM;

    esp_err_t err;
    if ((err = esp_netif_init()) != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;  // may already exist

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if ((err = esp_wifi_init(&cfg)) != ESP_OK) return err;
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if ((err = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK) return err;
    if ((err = esp_wifi_start()) != ESP_OK) return err;
    if ((err = esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE)) != ESP_OK) return err;

    if ((err = esp_now_init()) != ESP_OK) return err;
    if ((err = esp_now_register_recv_cb(on_recv)) != ESP_OK) return err;
    if ((err = esp_now_register_send_cb(on_sent)) != ESP_OK) return err;

    esp_read_mac(own_mac_.data(), ESP_MAC_WIFI_STA);
    started_ = true;
    ESP_LOGI(TAG, "ESP-NOW up on channel %u, URC MAC %s", channel, to_string(own_mac_).c_str());

    for (auto& r : robots_) {  // robots registered before start()
        if (!r->configured() || esp_now_is_peer_exist(r->mac().data())) continue;
        esp_now_peer_info_t peer;
        std::memset(&peer, 0, sizeof(peer));
        std::memcpy(peer.peer_addr, r->mac().data(), 6);
        peer.channel = 0;  // current channel
        peer.ifidx = WIFI_IF_STA;
        peer.encrypt = false;
        esp_now_add_peer(&peer);
    }
    return ESP_OK;
}

Robot& Link::add_robot(const std::string& name, const Mac& mac) {
    robots_.push_back(std::make_unique<Robot>(name, mac));
    Robot& r = *robots_.back();
    if (!r.configured()) {
        ESP_LOGW(TAG, "%s has no MAC configured (data/robots.json)", name.c_str());
    } else if (started_ && !esp_now_is_peer_exist(mac.data())) {
        esp_now_peer_info_t peer;
        std::memset(&peer, 0, sizeof(peer));
        std::memcpy(peer.peer_addr, mac.data(), 6);
        peer.ifidx = WIFI_IF_STA;
        esp_now_add_peer(&peer);
    }
    ESP_LOGI(TAG, "robot %s at %s", name.c_str(), to_string(mac).c_str());
    return r;
}

Robot* Link::find(const std::string& name) {
    for (auto& r : robots_)
        if (r->name() == name) return r.get();
    return nullptr;
}

bool Link::send_raw(const Mac& mac, const char* json) {
    if (!started_) return false;
    const std::vector<std::string> parts = frag::split(json, tx_id_);
    if (parts.empty()) {
        ESP_LOGW(TAG, "packet too long (%u bytes, at most %u)", unsigned(std::strlen(json)),
                 unsigned(frag::kMaxMessage));
        return false;
    }
    if (parts.size() > 1) ++tx_id_;
    for (const std::string& part : parts) {
        // A burst of fragments can fill ESP-NOW's send buffers: wait a little.
        esp_err_t err;
        for (int tries = 0;; ++tries) {
            err = esp_now_send(mac.data(), reinterpret_cast<const uint8_t*>(part.data()), part.size());
            if (err != ESP_ERR_ESPNOW_NO_MEM || tries == 20) break;
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "esp_now_send: %s", esp_err_to_name(err));
            return false;
        }
    }
    return true;
}

std::string Link::own_name() const {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "URC %02x:%02x", own_mac_[4], own_mac_[5]);
    return buf;
}

void Link::poll() {
    if (!s_rx) return;
    {
        // HELLO every 2 s to robots that want it: keeps control, and asks who has it.
        const int64_t t = esp_timer_get_time();
        for (auto& r : robots_) {
            if (!r->says_hello_ || !r->configured() || t - r->hello_us_ < 2'000'000) continue;
            r->hello_us_ = t;
            char json[64];
            std::snprintf(json, sizeof(json), "{\"type\":\"HELLO\",\"name\":\"%s\"}", own_name().c_str());
            send_raw(r->mac(), json);
        }
    }
    dropped_ = s_dropped;
    if (s_tx_ok != tx_ok_ || s_tx_fail != tx_fail_) {
        if (s_tx_fail != tx_fail_) ESP_LOGW(TAG, "send not acked (%u ok, %u failed)", unsigned(s_tx_ok), unsigned(s_tx_fail));
        else ESP_LOGI(TAG, "send acked (%u ok, %u failed)", unsigned(s_tx_ok), unsigned(s_tx_fail));
        tx_ok_ = s_tx_ok;
        tx_fail_ = s_tx_fail;
    }
    const int64_t now = esp_timer_get_time();
    RxPacket p;
    std::string msg;
    while (xQueueReceive(s_rx, &p, 0) == pdTRUE) {
        Robot* r = nullptr;
        for (auto& each : robots_) {
            if (each->mac() == p.mac) r = each.get();
        }
        if (!r) {
            ESP_LOGD(TAG, "<- unknown %s: %.60s", to_string(p.mac).c_str(), p.data);
            continue;
        }
        const uint32_t drops = r->joiner_.drops();
        const bool whole = r->joiner_.feed(p.data, size_t(p.len), now, msg);
        if (r->joiner_.drops() != drops) ESP_LOGW(TAG, "<- %s: incomplete long packet dropped", r->name().c_str());
        if (!whole || msg.empty() || msg[0] != '{') continue;  // keep-alives etc. (see peer/geek_bridge.py)
        if (msg.size() > frag::kPacket) ESP_LOGD(TAG, "<- %s: long packet, %u bytes", r->name().c_str(), unsigned(msg.size()));
        cJSON* packet = cJSON_ParseWithLength(msg.data(), msg.size());
        if (!packet || !cJSON_IsObject(packet)) {
            ESP_LOGW(TAG, "<- %s: not a JSON object: %.40s", r->name().c_str(), msg.c_str());
            cJSON_Delete(packet);
            continue;
        }
        if (!r->online(5000)) {
            ESP_LOGI(TAG, "<- %s %s (%d dBm)", r->name().c_str(), r->packets() ? "back" : "first packet", p.rssi);
        }
        r->apply(packet, p.rssi);
        for (auto& [id, fn] : listeners_) fn(*r, packet);
        cJSON_Delete(packet);
    }
    for (auto& each : robots_) {
        each->missions_.expire(now);
        const uint32_t drops = each->joiner_.drops();
        each->joiner_.expire(now);
        if (each->joiner_.drops() != drops) ESP_LOGW(TAG, "<- %s: long packet timed out", each->name().c_str());
    }
}

bool Link::inject(const std::string& robot, const char* json, int skip_part) {
    if (!s_rx) return false;
    const Robot* r = nullptr;
    for (auto& each : robots_) {
        if (each->name() == robot) r = each.get();
    }
    if (!r || !*json) return false;
    // Long ones are split, as a robot would send them, so this tests joining.
    static uint8_t id = 0;
    const std::vector<std::string> parts = frag::split(json, id++);
    if (parts.empty() || uxQueueSpacesAvailable(s_rx) < parts.size()) return false;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (int(i) == skip_part) continue;
        const std::string& part = parts[i];
        RxPacket p;
        p.mac = r->mac();
        p.rssi = -50;
        p.len = int(part.size());
        std::memcpy(p.data, part.data(), part.size());
        p.data[part.size()] = '\0';
        if (xQueueSend(s_rx, &p, 0) != pdTRUE) return false;
    }
    return true;
}

int Link::subscribe(Listener fn) {
    listeners_.emplace_back(next_listener_, std::move(fn));
    return next_listener_++;
}

void Link::unsubscribe(int id) {
    for (auto it = listeners_.begin(); it != listeners_.end(); ++it) {
        if (it->first == id) {
            listeners_.erase(it);
            return;
        }
    }
}

}  // namespace comms
