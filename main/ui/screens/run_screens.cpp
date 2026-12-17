#include "ui/screens/run_screens.h"

#include <memory>

#include "esp_log.h"
#include "ui/nav/navigator.h"
#include "ui/screens/calibrate_run.h"
#include "ui/screens/mission_windows.h"
#include "ui/screens/roz_run.h"

namespace ui {

namespace {
constexpr const char* TAG = "run";
}

void run_mission(board::Board& b, comms::Robot& robot, const std::string& category, const comms::Mission& mission,
                 lv_color_t accent, const std::string& default_screen) {
    const std::string screen = mission.screen.empty() ? default_screen : mission.screen;
    Navigator& nav = Navigator::get();
    ESP_LOGI(TAG, "%s: %s / %s on screen '%s'", robot.name().c_str(), category.c_str(), mission.name.c_str(),
             screen.c_str());
    if (screen == "roz-nav") {
        nav.push(make_roz_run(b, robot, mission.name, category));
    } else if (screen == "calibrate") {
        nav.push(make_calibrate_run(b, robot, category, mission, accent));
    } else if (screen == "sample") {
        nav.push(std::make_shared<RunWindow>(b, robot, mission.name, accent, RunOptions{category, false, ""}));
    } else {
        RunOptions o{category, true, ""};
        if (screen != "telemetry") o.hint = "screen '" + screen + "' isn't on this URC: showing the generic one";
        nav.push(std::make_shared<RunWindow>(b, robot, mission.name, accent, o));
    }
}

}  // namespace ui
