// Lossless macro body compression (format v5). No dependencies.
// Every value is predicted from the ones before it, and only the difference is stored with an
// adaptive binary range coder. Floating point values are handled as raw bits: nothing is rounded.
#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <vector>

namespace gdbot::codec {

    inline constexpr int kColumns = 14; // 10 player-state columns + 4 input columns

    struct Model {
        uint16_t len[kColumns][65][128]; // bit length of the difference, given the previous length
        uint16_t top[kColumns][65][16];  // its highest bits below the leading 1
        uint8_t last[kColumns];
        Model() {
            std::fill_n(&len[0][0][0], kColumns * 65 * 128, (uint16_t)1024);
            std::fill_n(&top[0][0][0], kColumns * 65 * 16, (uint16_t)1024);
            std::fill_n(last, kColumns, (uint8_t)0);
        }
    };

    struct Encoder {
        std::vector<uint8_t>& out;
        std::unique_ptr<Model> m = std::make_unique<Model>();
        uint64_t low = 0, pending = 1;
        uint32_t range = 0xFFFFFFFFu;
        uint8_t cache = 0;

        void shift() {
            if ((uint32_t)low < 0xFF000000u || (low >> 32) != 0) {
                uint8_t carry = (uint8_t)(low >> 32), temp = cache;
                do { out.push_back((uint8_t)(temp + carry)); temp = 0xFF; } while (--pending != 0);
                cache = (uint8_t)((uint32_t)low >> 24);
            }
            pending++;
            low = (uint32_t)((uint32_t)low << 8);
        }
        void bit(uint16_t& p, int b) {
            uint32_t bound = (range >> 11) * p;
            if (!b) { range = bound; p += (2048 - p) >> 4; }
            else { low += bound; range -= bound; p -= p >> 4; }
            while (range < (1u << 24)) { range <<= 8; shift(); }
        }
        void raw(int b) {
            range >>= 1;
            if (b) low += range;
            while (range < (1u << 24)) { range <<= 8; shift(); }
        }
        void value(int col, uint64_t v) {
            int n = std::bit_width(v);
            auto& tree = m->len[col][m->last[col]];
            for (int i = 6, node = 1; i >= 0; i--) {
                int b = (n >> i) & 1;
                bit(tree[node], b);
                node = node * 2 + b;
            }
            for (int i = n - 2, node = 1; i >= 0; i--) {
                int b = (int)((v >> i) & 1);
                if (i >= n - 4) { bit(m->top[col][n][node], b); node = node * 2 + b; }
                else raw(b);
            }
            m->last[col] = (uint8_t)n;
        }
        void finish() { for (int i = 0; i < 5; i++) shift(); }
    };

    struct Decoder {
        std::vector<uint8_t> const& in;
        size_t pos;
        std::unique_ptr<Model> m = std::make_unique<Model>();
        uint32_t range = 0xFFFFFFFFu, code = 0;
        bool ok = true;

        Decoder(std::vector<uint8_t> const& data, size_t start) : in(data), pos(start) {
            for (int i = 0; i < 5; i++) code = (code << 8) | next();
        }
        uint8_t next() {
            if (pos < in.size()) return in[pos++];
            ok = false;
            return 0;
        }
        void normalize() { while (range < (1u << 24)) { range <<= 8; code = (code << 8) | next(); } }
        int bit(uint16_t& p) {
            uint32_t bound = (range >> 11) * p;
            int b;
            if (code < bound) { range = bound; p += (2048 - p) >> 4; b = 0; }
            else { code -= bound; range -= bound; p -= p >> 4; b = 1; }
            normalize();
            return b;
        }
        int raw() {
            range >>= 1;
            int b = code >= range;
            if (b) code -= range;
            normalize();
            return b;
        }
        uint64_t value(int col) {
            auto& tree = m->len[col][m->last[col]];
            int node = 1;
            for (int i = 0; i < 7; i++) node = node * 2 + bit(tree[node]);
            int n = node - 128;
            if (n > 64) { ok = false; return 0; }
            uint64_t v = n ? 1 : 0;
            for (int i = n - 2, t = 1; i >= 0; i--) {
                int b;
                if (i >= n - 4) { b = bit(m->top[col][n][t]); t = t * 2 + b; }
                else b = raw();
                v = (v << 1) | (uint64_t)b;
            }
            m->last[col] = (uint8_t)n;
            return v;
        }
    };

    // signed differences -> small unsigned numbers (all arithmetic wraps, so nothing is ever lost)
    inline uint64_t zig(uint64_t d) { return (d << 1) ^ (0 - (d >> 63)); }
    inline uint64_t unzig(uint64_t z) { return (z >> 1) ^ (0 - (z & 1)); }

    template <class T> uint64_t bitsOf(T v) {
        if constexpr (std::is_same_v<T, double>) return std::bit_cast<uint64_t>(v);
        else return std::bit_cast<uint32_t>(v);
    }
    template <class T> void fromBits(T& v, uint64_t b) {
        if constexpr (std::is_same_v<T, double>) v = std::bit_cast<double>(b);
        else v = std::bit_cast<float>((uint32_t)b);
    }

    // one player-state field over every sample: store the change of the change
    template <class Frames, class Get>
    void putColumn(Encoder& e, int col, Frames const& frames, Get get) {
        uint64_t prev = 0, step = 0;
        for (auto const& f : frames) {
            uint64_t v = bitsOf(get(f));
            e.value(col, zig(v - prev - step));
            step = v - prev;
            prev = v;
        }
    }
    template <class Frames, class Get>
    void getColumn(Decoder& d, int col, Frames& frames, Get get) {
        uint64_t prev = 0, step = 0;
        for (auto& f : frames) {
            uint64_t v = prev + step + unzig(d.value(col));
            fromBits(get(f), v);
            step = v - prev;
            prev = v;
        }
    }

#define GDBOT_COLUMNS(OP, stream) \
    OP(stream, 0, frames, [](auto& f) -> auto& { return f.p1.x; });    \
    OP(stream, 1, frames, [](auto& f) -> auto& { return f.p1.y; });    \
    OP(stream, 2, frames, [](auto& f) -> auto& { return f.p1.xVel; }); \
    OP(stream, 3, frames, [](auto& f) -> auto& { return f.p1.yVel; }); \
    OP(stream, 4, frames, [](auto& f) -> auto& { return f.p1.rot; });  \
    OP(stream, 5, frames, [](auto& f) -> auto& { return f.p2.x; });    \
    OP(stream, 6, frames, [](auto& f) -> auto& { return f.p2.y; });    \
    OP(stream, 7, frames, [](auto& f) -> auto& { return f.p2.xVel; }); \
    OP(stream, 8, frames, [](auto& f) -> auto& { return f.p2.yVel; }); \
    OP(stream, 9, frames, [](auto& f) -> auto& { return f.p2.rot; });

    template <class Macro>
    void encodeBody(Macro const& macro, std::vector<uint8_t>& out) {
        Encoder e{out};
        uint32_t last = 0;
        for (auto const& i : macro.inputs) {
            e.value(10, zig((uint64_t)i.frame - (uint64_t)last));
            e.value(11, i.button);
            e.value(12, (i.down ? 1u : 0u) | (i.p1 ? 2u : 0u));
            e.value(13, i.half);
            last = i.frame;
        }
        auto const& frames = macro.frames;
        GDBOT_COLUMNS(putColumn, e)
        e.finish();
    }

    // macro.inputs and macro.frames must already have the right sizes
    template <class Macro>
    bool decodeBody(std::vector<uint8_t> const& data, size_t start, Macro& macro) {
        Decoder d(data, start);
        uint32_t last = 0;
        for (auto& i : macro.inputs) {
            i.frame = (uint32_t)((uint64_t)last + unzig(d.value(10)));
            i.button = (uint8_t)d.value(11);
            auto flags = d.value(12);
            i.down = (flags & 1) != 0;
            i.p1 = (flags & 2) != 0;
            i.half = (uint8_t)d.value(13);
            last = i.frame;
            if (!d.ok) return false;
        }
        auto& frames = macro.frames;
        GDBOT_COLUMNS(getColumn, d)
        return d.ok;
    }

#undef GDBOT_COLUMNS

    // bit-exact comparison, used to check every save before it is written
    template <class Macro>
    bool same(Macro const& a, Macro const& b) {
        if (a.inputs.size() != b.inputs.size() || a.frames.size() != b.frames.size()) return false;
        for (size_t k = 0; k < a.inputs.size(); k++) {
            auto const& x = a.inputs[k];
            auto const& y = b.inputs[k];
            if (x.frame != y.frame || x.button != y.button || x.down != y.down || x.p1 != y.p1 || x.half != y.half) return false;
        }
        auto state = [](auto const& x, auto const& y) {
            return bitsOf(x.x) == bitsOf(y.x) && bitsOf(x.y) == bitsOf(y.y) && bitsOf(x.xVel) == bitsOf(y.xVel)
                && bitsOf(x.yVel) == bitsOf(y.yVel) && bitsOf(x.rot) == bitsOf(y.rot);
        };
        for (size_t k = 0; k < a.frames.size(); k++) {
            if (!state(a.frames[k].p1, b.frames[k].p1) || !state(a.frames[k].p2, b.frames[k].p2)) return false;
        }
        return true;
    }

} // namespace gdbot::codec
