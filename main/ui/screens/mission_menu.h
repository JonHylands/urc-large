// A robot's MISSIONS: the categories and missions the robot describes
// (comms/missions.h), as chains of cards.
//
//   - Opening the robot's menu asks the robot for its categories (opened()).
//   - The MISSIONS card shows how that's going, and opens the chain of
//     category cards, or a lone category's missions directly.
//   - A category card asks for its missions and opens their chain when
//     they've arrived. Each mission card's RUN opens the run screen it names.
//   - A robot that doesn't answer (offline, or an older robot) gets one
//     category, Default, with one mission, Sample, which sends nothing.
#pragma once

#include <map>
#include <memory>
#include <string>

#include "board/board.h"
#include "comms/link.h"
#include "ui/nav/navigator.h"
#include "ui/screens/card_window.h"

namespace ui {

class MissionMenu : public std::enable_shared_from_this<MissionMenu> {
public:
    // `default_screen`: the run screen for missions that name none.
    MissionMenu(board::Board& b, comms::Robot& robot, lv_color_t accent, std::string default_screen);
    ~MissionMenu();

    // The robot's menu was opened: ask again.
    void opened();
    // The MISSIONS card for the robot's menu.
    MenuItem item();

private:
    struct Category {
        comms::MissionCategory data;
        lv_color_t accent;
        bool sample;  // the stand-in Default category
    };
    std::vector<Category> categories() const;
    CardStatus status(lv_color_t accent);
    CardStatus category_status(const std::string& name, lv_color_t accent);
    void tap();
    void open_category(const std::string& name);
    void push_categories();
    void push_missions(const Category& c);
    void poll();  // while waiting to open something
    void wait();

    board::Board& board_;
    comms::Robot& robot_;
    lv_color_t accent_;
    std::string default_screen_;

    int64_t asked_us_ = 0;  // when stage 1 was last sent
    bool waiting_categories_ = false;  // MISSIONS tapped while they were loading
    std::string waiting_category_;     // a category tapped while its list was loading
    std::map<std::string, bool> asked_this_visit_;  // categories asked since opened()
    const Window* waiting_from_ = nullptr;  // the card tapped; nothing opens if it's no longer shown
    lv_timer_t* timer_ = nullptr;

    // Chains kept while what they show is unchanged (so they reopen where
    // they were left).
    ChainPtr categories_chain_;
    std::string categories_sig_;
    std::map<std::string, std::pair<std::string, ChainPtr>> mission_chains_;  // name -> (signature, chain)
};

}  // namespace ui
