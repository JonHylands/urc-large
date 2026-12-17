// Desktop test for comms/fragment.h:
//   g++ -std=c++17 -Wall -Icomponents/comms/include components/comms/test/fragment_test.cpp -o /tmp/ft && /tmp/ft
#include "comms/fragment.h"

#include <cassert>
#include <cstdio>

using namespace comms::frag;

static std::string text(size_t n) {
    std::string s;
    for (size_t i = 0; i < n; ++i) s += char('a' + i % 26);
    return s;
}

int main() {
    // Small messages are unchanged.
    for (size_t n : {size_t(1), size_t(100), kPacket}) {
        auto parts = split(text(n), 7);
        assert(parts.size() == 1 && parts[0] == text(n));
    }
    // Long ones split, and every part fits a packet.
    for (size_t n : {kPacket + 1, size_t(1000), kMaxMessage}) {
        const std::string m = text(n);
        auto parts = split(m, 0xab);
        assert(parts.size() == (n + kChunk - 1) / kChunk);
        Joiner j;
        std::string out;
        for (size_t i = 0; i < parts.size(); ++i) {
            assert(parts[i].size() <= kPacket && is_fragment(parts[i].data(), parts[i].size()));
            const bool done = j.feed(parts[i].data(), parts[i].size(), int64_t(i) * 1000, out);
            assert(done == (i + 1 == parts.size()));
        }
        assert(out == m && j.drops() == 0 && !j.pending());
    }
    assert(split(text(kMaxMessage + 1), 0).empty());

    // A missing middle part drops the message; the next one still gets through.
    {
        auto a = split(text(800), 1), b = split(text(600), 2);
        Joiner j;
        std::string out;
        assert(!j.feed(a[0].data(), a[0].size(), 0, out));
        assert(!j.feed(a[2].data(), a[2].size(), 0, out));  // gap
        assert(j.drops() == 1);
        assert(!j.feed(a[3].data(), a[3].size(), 0, out));  // orphan: not counted again
        assert(j.drops() == 1);
        bool done = false;
        for (auto& p : b) done = j.feed(p.data(), p.size(), 0, out);
        assert(done && out == text(600) && j.drops() == 1);
    }
    // A new message before the old one finished.
    {
        auto a = split(text(800), 1), b = split(text(300), 2);
        Joiner j;
        std::string out;
        j.feed(a[0].data(), a[0].size(), 0, out);
        j.feed(b[0].data(), b[0].size(), 0, out);
        assert(j.feed(b[1].data(), b[1].size(), 0, out) && out == text(300) && j.drops() == 1);
    }
    // Plain packets between fragments pass through and don't disturb them.
    {
        auto a = split(text(500), 3);
        Joiner j;
        std::string out;
        j.feed(a[0].data(), a[0].size(), 0, out);
        assert(j.feed("{\"rv\":7}", 8, 0, out) && out == "{\"rv\":7}");
        j.feed(a[1].data(), a[1].size(), 0, out);
        assert(j.feed(a[2].data(), a[2].size(), 0, out) && out == text(500) && j.drops() == 0);
    }
    // Timeout.
    {
        auto a = split(text(500), 4);
        Joiner j;
        std::string out;
        j.feed(a[0].data(), a[0].size(), 0, out);
        j.expire(kTimeoutUs + 1);
        assert(j.drops() == 1 && !j.pending());
        assert(!j.feed(a[1].data(), a[1].size(), kTimeoutUs + 2, out));
    }
    // The bridge's 1-byte keep-alive isn't a fragment.
    {
        Joiner j;
        std::string out;
        assert(j.feed("~", 1, 0, out) && out == "~");
    }
    std::puts("fragment_test: ok");
}
