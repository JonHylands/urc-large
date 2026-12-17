#include "robots.h"

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "cJSON.h"
#include "comms/link.h"
#include "esp_log.h"
#include "storage.h"
#include "ui/images.h"
#include "ui/images/roz_topdown.h"
#include "ui/control_overlay.h"
#include "ui/screens/card_previews.h"
#include "ui/screens/mission_menu.h"
#include "ui/screens/roz_sensors.h"
#include "ui/screens/robot_windows.h"


namespace robots {

namespace {

namespace cards = ui::cards;

constexpr const char* TAG = "robots";

// Each robot's MAC, from /data/robots.json (data/robots.json in the repo,
// gitignored; see data/robots.example.json):
//   {"ROZ": "34:85:18:ab:f6:50", ...}   or   {"ROZ": {"mac": "..."}, ...}
// A robot that's missing or empty gets a zero MAC: "no MAC set".
std::map<std::string, comms::Mac> load_macs(const char* path) {
    std::map<std::string, comms::Mac> out;
    FILE* f = std::fopen(path, "rb");
    if (!f) {
        ESP_LOGW(TAG, "%s not found: no robot has a MAC (copy data/robots.example.json)", path);
        return out;
    }
    std::string text;
    char buf[256];
    for (size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) text.append(buf, n);
    std::fclose(f);
    cJSON* root = cJSON_Parse(text.c_str());
    if (!cJSON_IsObject(root)) {
        ESP_LOGE(TAG, "%s isn't a JSON object: no robot has a MAC", path);
        cJSON_Delete(root);
        return out;
    }
    const cJSON* item;
    cJSON_ArrayForEach(item, root) {
        if (item->string[0] == '_') continue;  // comments
        const cJSON* v = cJSON_IsObject(item) ? cJSON_GetObjectItemCaseSensitive(item, "mac") : item;
        if (!cJSON_IsString(v) || !*v->valuestring) continue;
        unsigned b[6];
        char extra;
        if (std::sscanf(v->valuestring, "%2x:%2x:%2x:%2x:%2x:%2x%c", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5],
                        &extra) != 6) {
            ESP_LOGE(TAG, "%s: %s's MAC '%s' isn't aa:bb:cc:dd:ee:ff", path, item->string, v->valuestring);
            continue;
        }
        out[item->string] = {uint8_t(b[0]), uint8_t(b[1]), uint8_t(b[2]), uint8_t(b[3]), uint8_t(b[4]), uint8_t(b[5])};
    }
    cJSON_Delete(root);
    return out;
}

// The robot's missions come from the robot (ui/screens/mission_menu.h).
// Each menu keeps one MissionMenu for the life of the program.
std::shared_ptr<ui::MissionMenu> missions(board::Board& b, comms::Robot& robot, lv_color_t accent,
                                          const char* default_screen) {
    return std::make_shared<ui::MissionMenu>(b, robot, accent, default_screen);
}

// Not ported yet: the card shows its preview and says so.
ui::MenuItem todo(const char* label, ui::CardPreview preview, ui::CardStatusFn status = cards::todo_status()) {
    return {label, nullptr, std::move(preview), std::move(status), ""};
}

}  // namespace

ui::ChainPtr build_chain(board::Board& b) {
    auto& link = comms::Link::get();
    const std::string path = std::string(storage::kBasePath) + "/robots.json";
    auto macs = load_macs(path.c_str());
    comms::Robot& crawler = link.add_robot("CRAWLER", macs["CRAWLER"]);
    comms::Robot& pendu = link.add_robot("PENDU", macs["PENDU"]);
    comms::Robot& roz = link.add_robot("ROZ", macs["ROZ"]);

    const lv_color_t orange = lv_color_make(255, 152, 0);
    const lv_color_t purple = lv_color_make(156, 39, 176);
    const lv_color_t blue = lv_color_make(33, 150, 243);
    const lv_color_t green = lv_color_make(76, 175, 80);

    using ui::RobotWindow;
    // Run screens, for missions that name none (ui/screens/run_screens.h).
    auto crawler_missions = missions(b, crawler, orange, "telemetry");
    auto pendu_missions = missions(b, pendu, purple, "telemetry");
    auto roz_missions = missions(b, roz, blue, "roz-nav");
    // Roz keeps one URC in control (ui/control_overlay.h): say hello, and gate its menu.
    roz.set_says_hello(true);
    ui::watch_control_requests(roz, blue);
    ui::MenuItem roz_mission_item = roz_missions->item();
    roz_mission_item.action = ui::control_gate(roz, blue, roz_mission_item.action);
    // So does Crawler (crawler/python/autonomy/control.py). Its STM32 also watches the HELLOs:
    // once it has seen one, six seconds without one while a mission runs stops the robot.
    crawler.set_says_hello(true);
    ui::watch_control_requests(crawler, orange);
    ui::MenuItem crawler_mission_item = crawler_missions->item();
    crawler_mission_item.action = ui::control_gate(crawler, orange, crawler_mission_item.action);
    return std::make_shared<ui::WindowChain>(
        "robots",
        std::vector<ui::WindowPtr>{
            std::make_shared<RobotWindow>(
                "CRAWLER", &ui::images::crawler(), orange,
                std::vector<ui::MenuItem>{crawler_mission_item,
                                          todo("SENSORS", cards::radar(crawler), cards::link_status(crawler)),
                                          todo("MOTORS", cards::gauge())},
                [crawler_missions] { crawler_missions->opened(); }),
            std::make_shared<RobotWindow>(
                "PENDU", &ui::images::pendu(), purple,
                std::vector<ui::MenuItem>{pendu_missions->item(),
                                          todo("SENSORS", cards::radar(pendu), cards::link_status(pendu)),
                                          todo("PID", cards::response())},
                [pendu_missions] { pendu_missions->opened(); }),
            std::make_shared<RobotWindow>(
                "ROZ", &ui::images::roz(), blue,
                std::vector<ui::MenuItem>{
                    roz_mission_item,
                    ui::MenuItem{"SENSORS", ui::control_gate(roz, blue, [&b, &roz] { ui::Navigator::get().push(ui::make_roz_sensors(b, roz)); }),
                                 cards::radar(roz, &roz_topdown, roz_topdown_geom::kAnchorX, roz_topdown_geom::kAnchorY),
                                 cards::link_status(roz), ""},
                    ui::MenuItem{"SERVOS", ui::control_gate(roz, blue, [&b, &roz] { ui::Navigator::get().push(ui::make_roz_servos(b, roz)); }),
                                 cards::servo_ring(roz, 16), cards::hottest_status(roz), ""},
                    ui::MenuItem{"POWER", ui::control_gate(roz, blue, [&b, &roz] { ui::Navigator::get().push(ui::make_roz_power(b, roz)); }),
                                 cards::power(), cards::link_status(roz), ""}},
                [roz_missions] { roz_missions->opened(); }),
            std::make_shared<RobotWindow>("TTROBOT", &ui::images::ttrobot(), green, std::vector<ui::MenuItem>{}),
        });
}

}  // namespace robots
