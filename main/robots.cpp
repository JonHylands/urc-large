#include "robots.h"

#include <memory>
#include <string>
#include <vector>

#include "comms/link.h"
#include "ui/images.h"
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

comms::Mac mac(const uint8_t (&m)[6]) { return {m[0], m[1], m[2], m[3], m[4], m[5]}; }

// MISSION opens a chain of the robot's missions (swipe between them), each
// with RUN. The chain is kept, so it reopens on the last one used.
ui::MenuItem mission_menu(board::Board& b, comms::Robot& robot, const std::vector<std::string>& missions,
                          ui::MissionWindow::RunAction run = nullptr) {
    std::vector<ui::WindowPtr> windows;
    for (const auto& m : missions) windows.push_back(std::make_shared<ui::MissionWindow>(b, robot, m, run));
    auto chain = std::make_shared<ui::WindowChain>(robot.name() + " missions", std::move(windows));
    return {"MISSION", [chain] { ui::Navigator::get().push(chain); }};
}

ui::MenuItem todo(const char* label) { return {label, nullptr}; }

}  // namespace

ui::ChainPtr build_chain(board::Board& b) {
    auto& link = comms::Link::get();
    comms::Robot& crawler = link.add_robot("CRAWLER", mac(secrets::CRAWLER_MAC));
    comms::Robot& pendu = link.add_robot("PENDU", mac(secrets::PENDU_MAC));
    comms::Robot& roz = link.add_robot("ROZ", mac(secrets::ROZ_MAC));

    using ui::RobotWindow;
    return std::make_shared<ui::WindowChain>(
        "robots",
        std::vector<ui::WindowPtr>{
            std::make_shared<RobotWindow>(
                "CRAWLER", &ui::images::crawler(), lv_color_make(255, 152, 0),
                std::vector<ui::MenuItem>{mission_menu(b, crawler, {"Magellan", "Waypoint", "Wander"}),
                                          todo("SENSORS"), todo("MOTORS")}),
            std::make_shared<RobotWindow>(
                "PENDU", &ui::images::pendu(), lv_color_make(156, 39, 176),
                std::vector<ui::MenuItem>{
                    mission_menu(b, pendu, {"Balance", "Quick Trip", "Line Follow", "Wander"}), todo("SENSORS"),
                    todo("PID")}),
            std::make_shared<RobotWindow>(
                "ROZ", &ui::images::roz(), lv_color_make(33, 150, 243),
                // Roz's missions: python/roz/navigators.py MISSIONS.
                std::vector<ui::MenuItem>{
                    mission_menu(b, roz, {"Wander", "Quick Trip", "Simple", "Straight", "Sidestep", "Lidar Scan"},
                                 [](board::Board& bd, comms::Robot& r, const std::string& m) {
                                     ui::Navigator::get().push(ui::make_roz_run(bd, r, m));
                                 }),
                    ui::MenuItem{"SENSORS", [&b, &roz] { ui::Navigator::get().push(ui::make_roz_sensors(b, roz)); }},
                    todo("SERVOS")}),
            std::make_shared<RobotWindow>("TTROBOT", &ui::images::ttrobot(), lv_color_make(76, 175, 80),
                                          std::vector<ui::MenuItem>{}),
        });
}

}  // namespace robots
