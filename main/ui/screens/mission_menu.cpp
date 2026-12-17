#include "ui/screens/mission_menu.h"

#include <cctype>
#include <cstdio>
#include <utility>

#include "esp_log.h"
#include "esp_timer.h"
#include "ui/draw.h"
#include "ui/screens/card_previews.h"
#include "ui/screens/mission_windows.h"
#include "ui/theme.h"

namespace ui {

using namespace draw;

namespace {

constexpr const char* TAG = "missions";
constexpr const char* kBullet = "  \xE2\x80\xA2  ";        // •
constexpr const char* kEllipsis = "\xE2\x80\xA6";          // …
constexpr int64_t kReaskUs = 10'000'000;  // re-ask an unanswered robot this often, while MISSIONS shows

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

bool contains(const std::string& s, const char* word) {
    return upper(s).find(upper(word)) != std::string::npos;
}

comms::MissionCategory default_category() {
    comms::MissionCategory c;
    c.name = "Default";
    c.desc = "The robot hasn't described its missions: it's offline, or doesn't know how yet.";
    c.state = comms::LoadState::Ready;
    comms::Mission m;
    m.name = "Sample";
    m.screen = "sample";
    m.desc = "A placeholder. It opens the generic run screen and sends nothing to the robot. The robot's own "
             "missions appear here once it's on and answers the URC.";
    c.missions.push_back(m);
    c.count = 1;
    return c;
}

// What a list of missions looks like, to tell when a chain must be rebuilt.
std::string signature(const comms::MissionCategory& c) {
    std::string s;
    for (const auto& m : c.missions) {
        s += m.name + '\x1f' + m.screen + '\x1f' + m.desc + '\x1f';
        for (const auto& step : m.steps) s += step + '\x1e';
        s += '\x1d';
    }
    return s;
}

}  // namespace

MissionMenu::MissionMenu(board::Board& b, comms::Robot& robot, lv_color_t accent, std::string default_screen)
    : board_(b), robot_(robot), accent_(accent), default_screen_(std::move(default_screen)) {}

MissionMenu::~MissionMenu() {
    if (timer_) lv_timer_delete(timer_);
}

void MissionMenu::opened() {
    asked_this_visit_.clear();
    if (!robot_.configured()) return;
    robot_.request_categories();
    asked_us_ = esp_timer_get_time();
}

std::vector<MissionMenu::Category> MissionMenu::categories() const {
    std::vector<Category> out;
    const comms::MissionCatalog& cat = robot_.missions();
    if (cat.state() == comms::LoadState::Ready || !cat.categories().empty()) {
        for (const auto& c : cat.categories()) {
            out.push_back({c, c.has_accent ? lv_color_hex(c.accent) : accent_, false});
        }
    }
    if (out.empty()) out.push_back({default_category(), accent_, true});
    return out;
}

MenuItem MissionMenu::item() {
    auto self = shared_from_this();
    MenuItem m;
    m.label = "MISSIONS";
    m.action = [self] { self->tap(); };
    m.preview = cards::route();
    m.status = [self](lv_color_t accent) { return self->status(accent); };
    return m;
}

CardStatus MissionMenu::status(lv_color_t accent) {
    const Palette& pal = palette();
    const comms::MissionCatalog& cat = robot_.missions();
    char buf[64];
    if (!robot_.configured()) return {"sample only (no MAC set)", kDim};
    switch (cat.state()) {
        case comms::LoadState::Loading:
            return {std::string("loading missions") + kEllipsis, kDim};
        case comms::LoadState::Ready: {
            const auto& cs = cat.categories();
            if (cs.empty()) return {"the robot has no missions", pal.warning};
            if (cs.size() == 1) {
                std::snprintf(buf, sizeof(buf), "%d missions%s%s", cs[0].count, kBullet, cs[0].name.c_str());
            } else {
                std::snprintf(buf, sizeof(buf), "%u categories", unsigned(cs.size()));
            }
            return {buf, tint(accent)};
        }
        case comms::LoadState::Unasked:
        case comms::LoadState::Failed:
            // Ask again now and then while this shows (the robot may have
            // been switched on since).
            if (esp_timer_get_time() - asked_us_ > kReaskUs) {
                robot_.request_categories();
                asked_us_ = esp_timer_get_time();
            }
            if (cat.state() == comms::LoadState::Failed && robot_.online(5000)) {
                return {"robot didn't send missions", pal.warning};
            }
            return {std::string("offline") + kBullet + "sample only", kDim};
    }
    return {"", kDim};
}

void MissionMenu::tap() {
    if (robot_.missions().state() == comms::LoadState::Loading) {
        waiting_categories_ = true;  // opened when they arrive (or the request times out)
        wait();
        return;
    }
    push_categories();
}

void MissionMenu::push_categories() {
    const std::vector<Category> cats = categories();
    if (cats.size() == 1) {
        open_category(cats[0].data.name);
        return;
    }
    // Rebuild the chain only if the categories changed.
    std::string sig;
    for (const auto& c : cats) {
        char acc[12];
        std::snprintf(acc, sizeof(acc), "%06x", unsigned(lv_color_to_u32(c.accent) & 0xFFFFFF));
        sig += c.data.name + '\x1f' + c.data.desc + '\x1f' + acc + '\x1d';
    }
    if (!categories_chain_ || sig != categories_sig_) {
        std::string keep = categories_chain_ ? categories_chain_->current().name() : "";
        std::vector<WindowPtr> windows;
        size_t start = 0;
        auto self = shared_from_this();
        for (const auto& c : cats) {
            MenuItem m;
            m.label = upper(c.data.name);
            const std::string name = c.data.name;
            m.action = [self, name] { self->open_category(name); };
            m.preview = contains(name, "calib") ? cards::gauge() : cards::route();
            m.status = [self, name](lv_color_t accent) { return self->category_status(name, accent); };
            m.info = c.data.desc;
            if (m.label == keep) start = windows.size();
            windows.push_back(std::make_shared<CardWindow>(upper(robot_.name() + " missions"), c.accent, m));
        }
        categories_chain_ = std::make_shared<WindowChain>(robot_.name() + " categories", std::move(windows), start);
        categories_sig_ = sig;
    }
    Navigator::get().push(categories_chain_);
}

CardStatus MissionMenu::category_status(const std::string& name, lv_color_t accent) {
    const comms::MissionCategory* c = robot_.missions().find(name);
    if (!c) return {"", kDim};
    char buf[48];
    switch (c->state) {
        case comms::LoadState::Loading:
            return {std::string("loading") + kEllipsis, kDim};
        case comms::LoadState::Failed:
            if (c->missions.empty()) return {"couldn't load missions", palette().alert};
            [[fallthrough]];
        default:
            std::snprintf(buf, sizeof(buf), "%d mission%s", c->count, c->count == 1 ? "" : "s");
            return {buf, tint(accent)};
    }
}

void MissionMenu::open_category(const std::string& name) {
    for (const auto& c : categories()) {
        if (c.data.name != name) continue;
        if (c.sample) {
            push_missions(c);
            return;
        }
        // Ask for the list once per visit to the robot's menu; show it when
        // it arrives (or what's known, if it doesn't).
        const bool fresh = asked_this_visit_.count(name) && c.data.state == comms::LoadState::Ready;
        if (fresh) {
            push_missions(c);
        } else if (c.data.state == comms::LoadState::Loading) {
            waiting_category_ = name;
            wait();
        } else {
            robot_.request_missions(name);
            asked_this_visit_[name] = true;
            waiting_category_ = name;
            wait();
        }
        return;
    }
}

void MissionMenu::push_missions(const Category& c) {
    if (c.data.missions.empty()) {
        ESP_LOGW(TAG, "%s: category %s has no missions", robot_.name().c_str(), c.data.name.c_str());
        return;
    }
    const std::string sig = signature(c.data);
    auto& [old_sig, chain] = mission_chains_[c.data.name];
    if (!chain || old_sig != sig) {
        std::string keep = chain ? chain->current().name() : "";
        std::vector<WindowPtr> windows;
        size_t start = 0;
        for (const auto& m : c.data.missions) {
            if (m.name == keep) start = windows.size();
            windows.push_back(
                std::make_shared<MissionWindow>(board_, robot_, m, c.data.name, c.accent, default_screen_));
        }
        chain = std::make_shared<WindowChain>(robot_.name() + " " + c.data.name, std::move(windows), start);
        old_sig = sig;
    }
    Navigator::get().push(chain);
}

void MissionMenu::wait() {
    waiting_from_ = Navigator::get().current();
    if (timer_) return;
    timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MissionMenu*>(lv_timer_get_user_data(t))->poll(); }, 100,
                             this);
}

void MissionMenu::poll() {
    const comms::MissionCatalog& cat = robot_.missions();
    if (Navigator::get().current() != waiting_from_) {  // moved on: forget it
        waiting_categories_ = false;
        waiting_category_.clear();
    }
    if (waiting_categories_ && cat.state() != comms::LoadState::Loading) {
        waiting_categories_ = false;
        push_categories();  // Ready, or Failed: the Default category
    }
    if (!waiting_category_.empty()) {
        const comms::MissionCategory* c = cat.find(waiting_category_);
        if (!c) {
            waiting_category_.clear();
        } else if (c->state != comms::LoadState::Loading) {
            const std::string name = waiting_category_;
            waiting_category_.clear();
            if (!c->missions.empty()) {
                for (const auto& each : categories()) {
                    if (each.data.name == name) push_missions(each);
                }
            }
            // else: the card says "couldn't load missions"; a tap asks again
        }
    }
    if (!waiting_categories_ && waiting_category_.empty()) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
}

}  // namespace ui
