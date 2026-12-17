// Messages longer than one ESP-NOW packet (250 bytes), split into fragments
// and joined again at the other end.
//
// A message that fits is sent unchanged. A longer one goes as up to 16
// fragments, each "~IINC:" then a chunk: II is a message id (2 hex digits,
// rolling per sender), N the fragment's index and C the count (1 hex digit
// each, C written as count - 1). The same format is used by the robots' bridge
// (../urc/urc_peer) and by tools/robot_sim.py, via peer/frag.py.
//
// No ESP-IDF dependencies, so it can be tested on the desktop.
#pragma once

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace comms::frag {

constexpr size_t kPacket = 250;                 // ESP_NOW_MAX_DATA_LEN
constexpr size_t kHeader = 6;                   // "~IINC:"
constexpr size_t kChunk = kPacket - kHeader;    // 244
constexpr size_t kMaxParts = 16;
constexpr size_t kMaxMessage = kChunk * kMaxParts;  // 3904 (a little less with multi-byte text)
constexpr int64_t kTimeoutUs = 500 * 1000;      // a part missing this long drops the message

inline bool is_fragment(const char* data, size_t len) {
    return len >= kHeader && data[0] == '~' && data[5] == ':';
}

// The packets to send for `msg` (empty if it's too long). `id` is the
// sender's rolling message id; it's only used when the message is split.
// Chunks end on UTF-8 character boundaries, so each fragment is valid text
// (the GEEK bridge decodes them).
inline std::vector<std::string> split(const std::string& msg, uint8_t id) {
    if (msg.size() <= kPacket) return {msg};
    std::vector<std::string> chunks;
    for (size_t at = 0; at < msg.size();) {
        size_t n = std::min(kChunk, msg.size() - at);
        while (at + n < msg.size() && n > kChunk - 4 && (uint8_t(msg[at + n]) & 0xC0) == 0x80) --n;
        chunks.push_back(msg.substr(at, n));
        at += n;
        if (chunks.size() > kMaxParts) return {};
    }
    std::vector<std::string> out;
    out.reserve(chunks.size());
    for (size_t i = 0; i < chunks.size(); ++i) {
        char head[12];
        std::snprintf(head, sizeof(head), "~%02x%x%x:", unsigned(id), unsigned(i & 15),
                      unsigned((chunks.size() - 1) & 15));
        out.push_back(head + chunks[i]);
    }
    return out;
}

// Joins one sender's fragments. Plain packets pass straight through.
class Joiner {
public:
    // Feed one received packet. Returns true with the whole message in `out`
    // when one is complete (a plain packet always is). A partial message
    // abandoned on the way (a gap, a new id, a timeout or a malformed header)
    // is counted in drops().
    bool feed(const char* data, size_t len, int64_t now_us, std::string& out) {
        expire(now_us);
        if (!is_fragment(data, len)) {
            out.assign(data, len);
            return true;
        }
        int id, index, last;
        if (!hex(data + 1, 2, id) || !hex(data + 3, 1, index) || !hex(data + 4, 1, last)) {
            ++drops_;
            reset();
            return false;
        }
        if (index == 0) {
            if (active_) ++drops_;
            reset();
            active_ = true;
            id_ = id;
            count_ = last + 1;
        } else if (!active_ || id != id_ || index != next_ || last + 1 != count_) {
            if (active_) ++drops_;  // the partial message is lost; orphans after it aren't counted again
            reset();
            return false;
        }
        buf_.append(data + kHeader, len - kHeader);
        last_us_ = now_us;
        if (++next_ < count_) return false;
        out.swap(buf_);
        reset();
        return true;
    }

    // Drops a partial message whose next fragment is overdue.
    void expire(int64_t now_us) {
        if (active_ && now_us - last_us_ > kTimeoutUs) {
            ++drops_;
            reset();
        }
    }

    bool pending() const { return active_; }
    uint32_t drops() const { return drops_; }

private:
    void reset() {
        active_ = false;
        buf_.clear();
        next_ = count_ = 0;
    }

    static bool hex(const char* s, int n, int& v) {
        v = 0;
        for (int i = 0; i < n; ++i) {
            const char c = s[i];
            int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else return false;
            v = v * 16 + d;
        }
        return true;
    }

    bool active_ = false;
    int id_ = 0, next_ = 0, count_ = 0;
    int64_t last_us_ = 0;
    uint32_t drops_ = 0;
    std::string buf_;
};

}  // namespace comms::frag
