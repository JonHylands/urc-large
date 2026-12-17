#include "robots.h"

#include <memory>
#include <string>
#include <vector>

#include "comms/link.h"
#include "ui/images.h"
#include "ui/images/roz_topdown.h"
#include "ui/screens/card_previews.h"
#include "ui/screens/mission_menu.h"
#include "ui/screens/roz_sensors.h"
#include "ui/screens/robot_windows.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "main/secrets.h missing: robots have no MACs (copy secrets.example.h)"
#include "secrets.example.h"
#endif

namespace robots {

namespace {

namespace cards = ui::cards;

comms::Mac mac(const uint8_t (&m)[6]) { return {m[0], m[1], m[2], m[3], m[4], m[5]}; }

// The robot's missions come from the robot (ui/screens/mission_menu.h).
// Each menu keeps one MissionMenu for the life of the program.
std::shared_ptr<ui::MissionMenu> missions(board::Board& b, comms::Robot& robot, lv_color_t accent,
                                          const char* default_screen) {
    return std::make_shared<ui::MissionMenu>(b, robot, accent, default_screen);
}

// Not ported yet: the card shows its preview and says so.
ui::MenuItem todo(const char* label, ui::CardPreview preview, ui::CardStatusFn status = cards::todo_status()) {
    return {label, nullptr, std::move(preview), std::move(status)};
}

}  // namespace

ui::ChainPtr build_chain(board::Board& b) {
    auto& link = comms::Link::get();
    comms::Robot& crawler = link.add_robot("CRAWLER", mac(secrets::CRAWLER_MAC));
    comms::Robot& pendu = link.add_robot("PENDU", mac(secrets::PENDU_MAC));
    comms::Robot& roz = link.add_robot("ROZ", mac(secrets::ROZ_MAC));

    const lv_color_t orange = lv_color_make(255, 152, 0);
    const lv_color_t purple = lv_color_make(156, 39, 176);
    const lv_color_t blue = lv_color_make(33, 150, 243);
    const lv_color_t green = lv_color_make(76, 175, 80);

    using ui::RobotWindow;
    // Run screens, for missions that name none (ui/screens/run_screens.h).
    auto crawler_missions = missions(b, crawler, orange, "telemetry");
    auto pendu_missions = missions(b, pendu, purple, "telemetry");
    auto roz_missions = missions(b, roz, blue, "roz-nav");
    return std::make_shared<ui::WindowChain>(
        "robots",
        std::vector<ui::WindowPtr>{
            std::make_shared<RobotWindow>(
                "CRAWLER", &ui::images::crawler(), orange,
                std::vector<ui::MenuItem>{crawler_missions->item(),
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
                    roz_missions->item(),
                    ui::MenuItem{"SENSORS", [&b, &roz] { ui::Navigator::get().push(ui::make_roz_sensors(b, roz)); },
                                 cards::radar(roz, &roz_topdown, roz_topdown_geom::kAnchorX, roz_topdown_geom::kAnchorY),
                                 cards::link_status(roz)},
                    todo("SERVOS", cards::servo_ring(roz, 16), cards::hottest_status(roz))},
                [roz_missions] { roz_missions->opened(); }),
            std::make_shared<RobotWindow>("TTROBOT", &ui::images::ttrobot(), green, std::vector<ui::MenuItem>{}),
        });
}

}  // namespace robots
