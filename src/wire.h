#pragma once
#include <cstdint>
#include <cstring>

namespace nx {
constexpr int MaxBody = 1024, Head = 7;
inline uint16_t le(const uint8_t *p) {
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

// A frame is small enough to assemble in place. No pointers survive dispatch.
class Fields {
    const uint8_t *slots[65]{};

  public:
    bool parse(const uint8_t *p, int size) {
        int count = 0;
        while (size) {
            if (size < 2 || !p[0] || p[1] + 2 > size || ++count > 64)
                return false;
            int t = p[0], n = p[1] + 2;
            if (t < 65) {
                if (slots[t])
                    return false;
                slots[t] = p + 1;
            }
            size -= n;
            p += n;
        }
        return true;
    }
    uint32_t num(int t) const {
        const uint8_t *p = slots[t];
        if (!p)
            return 0;
        if (*p == 1)
            return p[1];
        if (*p == 2)
            return le(p + 1);
        if (*p == 4)
            return le(p + 1) | (uint32_t(le(p + 3)) << 16);
        return 0;
    }
    uint64_t wide(int t) const { return num(t) | (uint64_t(num(t + 1)) << 32); }
    template <size_t N> bool text(int t, char (&dst)[N]) const {
        const uint8_t *p = slots[t];
        dst[0] = 0;
        if (!p || *p >= N || memchr(p + 1, 0, *p))
            return false;
        memcpy(dst, p + 1, *p);
        dst[*p] = 0;
        return true;
    }
};

struct Packet {
    uint8_t bytes[Head + 384]{};
    int n = Head;
    bool ok = true;
    void put(int t, const void *p, size_t len) {
        if (len > 255 || n + 2 + len > sizeof(bytes)) {
            ok = false;
            return;
        }
        bytes[n++] = t;
        bytes[n++] = len;
        memcpy(bytes + n, p, len);
        n += len;
    }
    // Both targets are little endian. Encode explicitly for host tests.
    void value(int t, uint32_t v, int len = 4) {
        uint8_t b[] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
        put(t, b, len);
    }
    void small(int t, uint8_t v) { value(t, v, 1); }
    void word(int t, uint16_t v) { value(t, v, 2); }
    void wide(int t, uint64_t v) {
        value(t, v);
        value(t + 1, v >> 32);
    }
    void text(int t, const char *s) { put(t, s, strlen(s)); }
    void finish(uint16_t id, uint16_t seq) {
        bytes[0] = id;
        bytes[1] = id >> 8;
        bytes[3] = seq;
        bytes[4] = seq >> 8;
        bytes[5] = n - Head;
        bytes[6] = (n - Head) >> 8;
    }
};
} // namespace nx
