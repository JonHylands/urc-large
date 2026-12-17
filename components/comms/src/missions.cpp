#include "comms/missions.h"

#include <cstdlib>
#include <cstring>

namespace comms {

namespace {

std::string str(const cJSON* obj, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}

bool parse_accent(const cJSON* obj, uint32_t& out) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, "accent");
    if (cJSON_IsNumber(v)) {
        out = uint32_t(v->valuedouble) & 0xFFFFFF;
        return true;
    }
    if (!cJSON_IsString(v)) return false;
    const char* s = v->valuestring;
    if (*s == '#') ++s;
    if (std::strlen(s) != 6) return false;
    char* end = nullptr;
    const unsigned long rgb = std::strtoul(s, &end, 16);
    if (*end) return false;
    out = uint32_t(rgb);
    return true;
}

}  // namespace

const MissionCategory* MissionCatalog::find(const std::string& name) const {
    for (const auto& c : categories_)
        if (c.name == name) return &c;
    return nullptr;
}

MissionCategory* MissionCatalog::find_mut(const std::string& name) {
    for (auto& c : categories_)
        if (c.name == name) return &c;
    return nullptr;
}

void MissionCatalog::asked(int64_t now_us) {
    state_ = LoadState::Loading;
    asked_us_ = now_us;
    ++version_;
}

void MissionCatalog::asked(const std::string& category, int64_t now_us) {
    if (MissionCategory* c = find_mut(category)) {
        c->state = LoadState::Loading;
        c->asked_us = now_us;
        ++version_;
    }
}

void MissionCatalog::expire(int64_t now_us) {
    if (state_ == LoadState::Loading && now_us - asked_us_ > kTimeoutUs) {
        state_ = LoadState::Failed;
        ++version_;
    }
    for (auto& c : categories_) {
        if (c.state == LoadState::Loading && now_us - c.asked_us > kTimeoutUs) {
            c.state = LoadState::Failed;
            ++version_;
        }
    }
}

bool MissionCatalog::apply(const cJSON* p, const char* type) {
    if (std::strcmp(type, "categories") == 0) {
        const cJSON* list = cJSON_GetObjectItemCaseSensitive(p, "list");
        if (!cJSON_IsArray(list)) return true;
        std::vector<MissionCategory> cats;
        const cJSON* item;
        cJSON_ArrayForEach(item, list) {
            MissionCategory c;
            c.name = str(item, "name");
            if (c.name.empty()) continue;
            c.desc = str(item, "desc");
            c.has_accent = parse_accent(item, c.accent);
            const cJSON* n = cJSON_GetObjectItemCaseSensitive(item, "count");
            c.count = cJSON_IsNumber(n) ? n->valueint : 0;
            // Keep a list already loaded for a category of the same name.
            if (const MissionCategory* old = find(c.name); old && old->state == LoadState::Ready) {
                c.missions = old->missions;
                c.state = LoadState::Ready;
            }
            cats.push_back(std::move(c));
        }
        categories_ = std::move(cats);
        state_ = LoadState::Ready;
        ++version_;
        return true;
    }
    if (std::strcmp(type, "missions") == 0) {
        const std::string cat = str(p, "cat");
        const cJSON* list = cJSON_GetObjectItemCaseSensitive(p, "list");
        if (cat.empty() || !cJSON_IsArray(list)) return true;
        MissionCategory* c = find_mut(cat);
        if (!c) {  // a list for a category not announced: add it
            categories_.push_back(MissionCategory{});
            c = &categories_.back();
            c->name = cat;
        }
        c->missions.clear();
        const cJSON* item;
        cJSON_ArrayForEach(item, list) {
            Mission m;
            m.name = str(item, "name");
            if (m.name.empty()) continue;
            m.screen = str(item, "screen");
            m.desc = str(item, "desc");
            const cJSON* steps = cJSON_GetObjectItemCaseSensitive(item, "steps");
            const cJSON* s;
            cJSON_ArrayForEach(s, steps) {
                if (cJSON_IsString(s)) m.steps.push_back(s->valuestring);
            }
            c->missions.push_back(std::move(m));
        }
        c->count = int(c->missions.size());
        c->state = LoadState::Ready;
        ++version_;
        return true;
    }
    return false;
}

}  // namespace comms
