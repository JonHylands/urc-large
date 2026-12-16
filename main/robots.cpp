#include "robots.h"

#include <memory>
#include <string>
#include <vector>

#include "comms/link.h"
#include "ui/images.h"
#include "ui/images/roz_topdown.h"
#include "ui/screens/card_previews.h"
#include "ui/screens/mission_windows.h"
#include "ui/screens/roz_run.h"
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

// MISSIONS opens a chain of the robot's missions (swipe between them), each
// with RUN. The chain is kept, so it reopens on the last one used.
ui::MenuItem missions_item(board::Board& b, comms::Robot& robot, lv_color_t accent,
                           const std::vector<std::string>& missions, ui::MissionWindow::RunAction run = nullptr) {
    std::vector<ui::WindowPtr> windows;
    for (const auto& m : missions) windows.push_back(std::make_shared<ui::MissionWindow>(b, robot, m, accent, run));
    auto chain = std::make_shared<ui::WindowChain>(robot.name() + " missions", std::move(windows));
    return {"MISSIONS", [chain] { ui::Navigator::get().push(chain); }, cards::route(), cards::missions_status(chain)};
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
    return std::make_shared<ui::WindowChain>(
        "robots",
        std::vector<ui::WindowPtr>{
            std::make_shared<RobotWindow>(
                "CRAWLER", &ui::images::crawler(), orange,
                std::vector<ui::MenuItem>{missions_item(b, crawler, orange, {"Magellan", "Waypoint", "Wander"}),
                                          todo("SENSORS", cards::radar(crawler), cards::link_status(crawler)),
                                          todo("MOTORS", cards::gauge())}),
            std::make_shared<RobotWindow>(
                "PENDU", &ui::images::pendu(), purple,
                std::vector<ui::MenuItem>{
                    missions_item(b, pendu, purple, {"Balance", "Quick Trip", "Line Follow", "Wander"}),
                    todo("SENSORS", cards::radar(pendu), cards::link_status(pendu)), todo("PID", cards::response())}),
            std::make_shared<RobotWindow>(
                "ROZ", &ui::images::roz(), blue,
                // Roz's missions: python/roz/navigators.py MISSIONS.
                std::vector<ui::MenuItem>{
                    missions_item(b, roz, blue, {"Wander", "Quick Trip", "Simple", "Straight", "Sidestep", "Lidar Scan"},
                                  [](board::Board& bd, comms::Robot& r, const std::string& m) {
                                      ui::Navigator::get().push(ui::make_roz_run(bd, r, m));
                                  }),
                    ui::MenuItem{"SENSORS", [&b, &roz] { ui::Navigator::get().push(ui::make_roz_sensors(b, roz)); },
                                 cards::radar(roz, &roz_topdown, roz_topdown_geom::kAnchorX, roz_topdown_geom::kAnchorY),
                                 cards::link_status(roz)},
                    todo("SERVOS", cards::servo_ring(roz, 16), cards::hottest_status(roz))}),
            std::make_shared<RobotWindow>("TTROBOT", &ui::images::ttrobot(), green, std::vector<ui::MenuItem>{}),
        });
}

}  // namespace robots
