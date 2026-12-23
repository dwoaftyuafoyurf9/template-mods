#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include <vector>

// Heights are measured from the floor; times are seconds from the level start.
struct Generator {
    static constexpr int Block = 1, Spike = 8, CubePortal = 12, ShipPortal = 13,
                         YellowOrb = 36, SmallSpike = 39;
    static constexpr float T = 0.43f, H = 64.f;           // normal jump time and height
    static constexpr float V = 4.f * H / T, G = 8.f * H / (T * T);

    float speed, beat, first, length;
    std::function<void(int, float, float, float)> place; // id, x, y, rotation
    std::mt19937 rng;
    std::vector<float> clicks;                            // cube clicks, for testing

    int roll(int n) { return static_cast<int>(rng() % n); }
    float X(float t) const { return speed * t; }
    float onBeat(float t) const {
        return first + std::ceil(std::max(0.f, t - first) / beat - 0.001f) * beat;
    }
    void put(int id, float x, float y, float rot = 0.f) { place(id, x, y, rot); }
    static float fallTime(float height) { return (V + std::sqrt(V * V + 2.f * G * height)) / G; }

    // Each cube pattern starts with a click on beat t and returns when the cube lands.
    float spikes(float t, int count) {
        clicks.push_back(t);
        for (int i = 0; i < count; i++)
            put(Spike, X(t + T / 2.f) + (i - (count - 1) / 2.f) * 30.f, 15.f);
        return t + T;
    }

    // jump, then hit 1-3 orbs, each on the next beat (or half beat)
    float orbs(float t, int count) {
        float d = beat;
        while (d > 0.4f) d /= 2.f;
        if (d < 0.2f) d *= 2.f;
        float rise = V * d - G * d * d / 2.f;
        clicks.push_back(t);
        for (int k = 1; k <= count; k++) {
            clicks.push_back(t + k * d);
            put(YellowOrb, X(t + k * d), 15.f + k * rise);
        }
        float land = t + count * d + fallTime(count * rise);
        for (float x = X(t + 0.14f); x <= X(land - 0.14f); x += 30.f)
            put(SmallSpike, x, 8.f);
        return land;
    }

    // jump onto a platform, run along it, jump its end spikes on a later beat
    float platform(float t) {
        clicks.push_back(t);
        float t2 = onBeat(t + 0.55f);
        clicks.push_back(t2);
        float left = X(t + 0.17f), spikeX = X(t2 + T / 2.f);
        for (float x = left + 15.f; x <= spikeX + 15.f; x += 30.f) put(Block, x, 15.f);
        put(Spike, spikeX, 45.f);
        return t2 + fallTime(30.f);
    }

    void column(float x, float floorTop, float ceilBottom) {
        for (float y = floorTop - 15.f; y > -15.f; y -= 30.f) put(Block, x, y);
        for (float y = ceilBottom + 15.f; y < 330.f; y += 30.f) put(Block, x, y);
    }

    // ship: three diamond gates, the middle of each one on a beat
    void gates(float t) {
        float every = beat * std::ceil(1.35f / beat);
        float centre = 150.f;
        for (int g = 0; g < 3; g++) {
            float mid = X(t + g * every);
            for (int i = -4; i <= 4; i++) {
                float step = 30.f * std::max(0, std::abs(i) - 1);
                column(mid + i * 30.f, centre - 55.f - step, centre + 55.f + step);
            }
            if (g < 2)
                for (float x = mid + 150.f; x <= X(t + (g + 1) * every) - 150.f; x += 30.f) {
                    put(Spike, x, 15.f);
                    put(Spike, x, 285.f, 180.f);
                }
            centre = 120.f + 30.f * roll(3);
        }
    }

    // ship: spiked stair tunnel that turns up or down on the beat
    void stairs(float t) {
        float every = beat * std::ceil(0.7f / beat);
        float centre = 135.f, dir = 1.f, turn = t + every;
        int i = 0;
        for (float x = X(t); x <= X(t + 6.f * every); x += 30.f, i++) {
            if (x >= X(turn)) { dir = -dir; turn += every; }
            centre = std::clamp(centre + dir * 15.f, 120.f, 180.f);
            float low = centre - 75.f, high = centre + 75.f;
            if (i == 0) column(x, low, high); // wall so you cannot fly around it
            put(Block, x, low - 15.f);
            put(Block, x, high + 15.f);
            if (i % 2) {
                int id = i % 4 == 1 ? Spike : SmallSpike;
                float half = id == Spike ? 15.f : 7.f;
                put(id, x, low + half);
                put(id, x, high - half, 180.f);
            }
        }
    }

    float ship(float t, bool stairStyle) {
        put(ShipPortal, X(t), 45.f);
        float start = onBeat(t + 1.3f);
        float finish;
        if (stairStyle) {
            stairs(start);
            finish = start + 6.f * beat * std::ceil(0.7f / beat);
        } else {
            gates(start);
            finish = start + 2.f * beat * std::ceil(1.35f / beat);
        }
        float exit = finish + 0.7f;
        for (int i = 0; i < 4; i++) put(CubePortal, X(exit), 45.f + i * 90.f);
        return exit + 1.f;
    }

    void run(bool useOrbs, bool useShip) {
        float t = onBeat(1.5f);
        int events = 0, ships = 0, last = -1;
        while (t < length) {
            float free;
            if (useShip && ++events % 12 == 7 && t + 11.f < length) {
                free = ship(t, ships++ % 2 == 1);
            } else {
                int kind;
                do kind = roll(useOrbs ? 4 : 3); while (kind == last);
                last = kind;
                if (kind == 0) free = spikes(t, 1);
                else if (kind == 1) free = spikes(t, 2);
                else if (kind == 2) free = platform(t);
                else free = orbs(t, 1 + roll(3));
            }
            t = onBeat(free + 0.06f);
        }
    }
};
