// Frame window counter. Uses the loaded macro's inputs: moves one input earlier / later
// (in 1/1000ths of a physics tick) and replays until it finds where the player dies.
#pragma once

#include "bot.hpp"
#include <chrono>

namespace gdbot::count {

    inline constexpr int64_t SUB = 1000; // positions per physics tick

    struct In { int64_t pos; bool down; uint8_t button; bool p1; bool half; };
    struct Edge { int64_t ok = 0, fail = -1, limit = 0; };
    struct Row {
        size_t number; uint32_t frame; bool down, p1;
        double window = 0, early = 0, late = 0; // in 240 Hz frames
        bool needed = true, capped = false, over = false; // over: wider than 12, stored as 12
    };
    enum class Phase { Idle, Begin, Baseline, Search };

    struct State {
        Phase phase = Phase::Idle;
        std::vector<In> rec, run;
        size_t next = 0, index = 0, first = 0, last = 0;
        int64_t step = 0, start = 0, end = 0, goal = 0, offset = 0, unit = 1, ahead = 240;
        int side = 0, stall = 0;
        int64_t cap = 0;      // stop widening a window after this many steps (just over 12 frames)
        bool probing = false; // quick pass first, so wide windows are never walked step by step
        bool exact = true, dead = false, complete = false, own = false;
        double tps = 240.0;
        // m_currentProgress units per physics tick. Measured, never assumed: it is not always 1.
        int64_t per = 0, prev = -1;
        std::string warning;
        Edge edge[2]; // 0 = earlier, 1 = later
    };

    inline State s;
    inline std::vector<Row> rows;
    inline std::string message = "Load a macro, then press COUNT";
    inline std::string rowsFor; // macro name the results belong to

    inline bool active() { return s.phase != Phase::Idle; }

    inline int64_t stepOf(int64_t pos) { return pos / SUB; }

    inline int setting(char const* key, int def) { return Mod::get()->getSavedValue<int>(key, def); }
    inline void setSetting(char const* key, int v) { Mod::get()->setSavedValue<int>(key, v); }

    inline bool cbfFrames() { return setting("count-cbf", 0) != 0; }

    // The number that is displayed. CBF ON: the measured decimal. CBF OFF: below .5 rounds
    // down, .5 to .59 shows as .5, .6 and up rounds up. Under 1 frame is never rounded.
    inline double shown(double window) {
        double v = std::round(window * 1000.0) / 1000.0; // ignore float noise like 2.4999999
        if (cbfFrames() || v < 1.0) return v;
        double base = std::floor(v), frac = v - base;
        return frac < 0.4999 ? base : frac < 0.5999 ? base + 0.5 : base + 1.0;
    }
    inline std::string shownText(double window) {
        double r = shown(window);
        if (cbfFrames() || r < 1.0) return fmt::format("{:.2f}", r);
        return r == std::floor(r) ? fmt::format("{}", (long)r) : fmt::format("{:.1f}", r);
    }

    inline void send(GJBaseGameLayer* gl, bool down, int button, bool p1) {
        bool old = s.own;
        s.own = true;
        gl->handleButton(down, button, p1);
        s.own = old;
    }

    // forget everything without touching the level (quit / new level)
    inline void abort() {
        s = State{};
        Bot::get().counting = false;
    }

    inline void finish(PlayLayer* pl, std::string const& msg) {
        s.own = true;
        pl->resetLevel();
        abort();
        message = msg;
        note("GDBot: " + msg);
    }

    inline void stop() {
        if (auto pl = PlayLayer::get(); pl && active()) finish(pl, "Counting stopped");
    }

    inline bool start() {
        auto pl = PlayLayer::get();
        auto& b = Bot::get();
        if (!pl) return false;
        if (b.macro.inputs.empty()) { // never auto-load: the user loads it first
            message = "Load the macro first, then press COUNT";
            note("GDBot: load the macro first", NotificationIcon::Error);
            return false;
        }
        if (b.macro.usedNoclip()) {
            note("GDBot: this macro used noclip, so deaths can't be trusted", NotificationIcon::Error);
            return false;
        }
        if (b.macro.tps < 239.5f) {
            note("GDBot: macros below 240 TPS are not supported", NotificationIcon::Error);
            return false;
        }
        if (b.mode != Mode::Off) act::stop();

        s = State{};
        rows.clear();
        rowsFor = b.name;
        s.tps = b.macro.tps;
        s.start = b.macro.startFrame;
        for (auto const& i : b.macro.inputs) {
            if (i.frame < b.macro.startFrame) continue;
            s.rec.push_back({(int64_t)i.frame * SUB + (i.half ? SUB / 2 : 0), i.down, i.button, i.p1, i.half != 0});
        }
        std::stable_sort(s.rec.begin(), s.rec.end(), [](In const& x, In const& y) { return x.pos < y.pos; });
        if (s.rec.empty()) { note("GDBot: the macro has no inputs", NotificationIcon::Error); return false; }

        s.exact = setting("count-exact", 1) != 0;
        s.ahead = std::max(10, setting("count-ahead", 240));
        s.end = b.macro.frames.empty() ? stepOf(s.rec.back().pos) + s.ahead * 2 : (int64_t)b.macro.endFrame();
        int from = std::max(1, setting("count-from", 1));
        int to = setting("count-to", 0); // 0 = last input
        s.first = (size_t)from - 1;
        s.last = to <= 0 ? s.rec.size() : std::min(s.rec.size(), (size_t)to);
        if (s.first >= s.last) { note("GDBot: the FROM / TO range is empty", NotificationIcon::Error); return false; }

        b.stepper = false;
        b.snaps.clear();
        b.tpsAcc = 0;
        b.counting = true;
        s.phase = Phase::Begin;
        message = "Counting...";
        return true;
    }

    // respawn for a new trial; false (and cancelled) if we no longer respawn where the macro starts
    inline bool restart(PlayLayer* pl) {
        s.own = true;
        pl->resetLevel();
        send(pl, false, 1, true);
        send(pl, false, 1, false);
        s.own = false;
        s.next = 0;
        s.dead = false;
        s.complete = false;
        s.stall = 0;
        s.prev = -1;
        s.step = (int64_t)pl->m_gameState.m_currentProgress;
        if (s.step != s.start) {
            auto msg = fmt::format("Macro starts at frame {} but you respawn at {}", s.start, s.step);
            abort();
            message = msg;
            note("GDBot: " + msg, NotificationIcon::Error);
            return false;
        }
        return true;
    }

    inline void startTrial(PlayLayer* pl) {
        s.run = s.rec;
        if (s.phase == Phase::Search) {
            if (s.side < 0) { // control test: without this input (a press loses its release too)
                auto in = s.rec[s.index];
                s.run.erase(s.run.begin() + s.index);
                if (in.down && s.index < s.run.size() && !s.run[s.index].down
                    && s.run[s.index].button == in.button && s.run[s.index].p1 == in.p1) {
                    s.run.erase(s.run.begin() + s.index);
                }
            }
            else s.run[s.index].pos += (s.side == 0 ? -s.offset : s.offset) * s.unit;
        }
        restart(pl);
    }

    inline void report(PlayLayer* pl) {
        auto msg = fmt::format("Done: {} inputs, {} per tick{}", rows.size(), s.per, s.warning);
        finish(pl, msg);
        // play the macro with the marks, next frame (we are inside the game update here)
        Loader::get()->queueInMainThread([] {
            if (PlayLayer::get() && !active() && !rows.empty()) act::replay();
        });
    }

    inline void beginInput(PlayLayer* pl) {
        if (s.index >= s.last || stepOf(s.rec[s.index].pos) >= s.end) return report(pl);
        int64_t pos = s.rec[s.index].pos;
        s.goal = std::min(s.end, stepOf(pos) + s.ahead * s.per);
        int64_t lo = s.index > 0 ? s.rec[s.index - 1].pos : s.start * SUB;
        int64_t hi = s.goal * SUB - 1;
        if (s.index + 1 < s.rec.size()) hi = std::min(hi, s.rec[s.index + 1].pos);
        s.edge[0] = {0, -1, std::max<int64_t>(0, pos - lo) / s.unit};
        s.edge[1] = {0, -1, std::max<int64_t>(0, hi - pos) / s.unit};
        s.cap = (int64_t)std::ceil(12.0 * s.tps / 240.0 * (double)(s.per * SUB) / (double)s.unit) + 1;
        s.probing = s.exact;
        s.side = -1;
        startTrial(pl);
    }

    inline Row makeRow() {
        auto const& in = s.rec[s.index];
        auto pos = in.pos - (in.half ? s.per * SUB / 2 : 0); // back to the macro's frame number
        return Row{s.index + 1, (uint32_t)stepOf(pos), in.down, in.p1};
    }

    inline void advance(PlayLayer* pl) {
        for (;;) {
            while (s.side < 2) {
                auto& e = s.edge[s.side];
                // never widen past the cap (both sides together)
                auto limit = std::min(e.limit, std::max<int64_t>(0, s.cap - (s.side == 1 ? s.edge[0].ok : 0)));
                bool done = e.ok >= limit || (e.fail >= 0 && e.fail - e.ok <= 1);
                if (!done) {
                    if (s.exact && !s.probing) s.offset = e.ok + 1;
                    else if (e.fail < 0) s.offset = std::min(limit, std::max<int64_t>(1, e.ok * 2));
                    else s.offset = (e.ok + e.fail) / 2;
                    return startTrial(pl);
                }
                s.side++;
            }
            if (!s.probing || s.edge[0].ok + s.edge[1].ok >= s.cap) break;
            // narrow enough: now walk it step by step
            s.probing = false;
            s.side = 0;
            for (auto& e : s.edge) { e.ok = 0; e.fail = -1; }
        }
        double toFrames = (double)s.unit / (double)(s.per * SUB) * 240.0 / s.tps;
        Row r = makeRow();
        r.window = (double)(s.edge[0].ok + s.edge[1].ok + 1) * toFrames;
        r.early = (double)s.edge[0].ok * toFrames;
        r.late = (double)s.edge[1].ok * toFrames;
        r.capped = s.edge[0].fail < 0 || s.edge[1].fail < 0;
        if (r.window > 12.001) { r.window = 12.0; r.over = true; }
        rows.push_back(r);
        s.index++;
        beginInput(pl);
    }

    inline void trialDone(PlayLayer* pl, bool lived) {
        if (s.phase == Phase::Baseline) {
            if (!lived) { // count everything before the point where the replay dies
                s.end = s.step;
                s.warning = fmt::format(" (replay dies at frame {})", s.step);
            }
            if (s.per <= 0) s.per = 1;
            s.unit = std::max<int64_t>(1, std::llround(
                (double)(s.per * SUB) * s.tps / std::max(cbfFrames() ? 24000 : 2400, setting("count-res", 240000))));
            // finer than the chosen setting: find the edges with the quick search
            if (setting("count-res", 240000) < (cbfFrames() ? 24000 : 2400)) s.exact = false;
            for (auto& in : s.rec) {
                if (in.half) in.pos += (s.per - 1) * SUB / 2; // middle of the tick
            }
            s.phase = Phase::Search;
            s.index = s.first;
            return beginInput(pl);
        }
        if (s.side < 0) {
            if (lived) {
                Row r = makeRow();
                r.needed = false;
                rows.push_back(r);
                s.index++;
                return beginInput(pl);
            }
            s.side = 0;
            return advance(pl);
        }
        auto& e = s.edge[s.side];
        if (lived) e.ok = s.offset;
        else e.fail = s.offset;
        advance(pl);
    }

    // call at the start of every physics tick, before the game processes it
    inline void onTick(GJBaseGameLayer* gl) {
        s.step = (int64_t)gl->m_gameState.m_currentProgress;
        if (s.phase == Phase::Baseline && s.prev >= 0 && s.step > s.prev) {
            auto d = s.step - s.prev;
            if (s.per == 0 || d < s.per) s.per = d;
        }
        s.prev = s.step;
        while (s.next < s.run.size() && s.run[s.next].pos <= s.step * SUB) {
            auto in = s.run[s.next++];
            send(gl, in.down, in.button, in.p1);
        }
    }

    // is there an input partway through this tick for this player?
    inline bool pendingFor(PlayLayer* pl, PlayerObject* p) {
        if (s.next >= s.run.size()) return false;
        auto const& in = s.run[s.next];
        if (s.phase == Phase::Baseline) {
            // replay exactly like the bot does: only Click On Steps inputs split a tick
            if (!in.half || stepOf(in.pos) > s.step) return false;
        }
        else if (in.pos >= (s.step + s.per) * SUB) return false;
        return p == (in.p1 ? pl->m_player1 : pl->m_player2);
    }

    // how far into the current tick an input lands (0..1)
    inline float fracOf(In const& in) {
        if (s.phase == Phase::Baseline) return 0.5f;
        auto into = in.pos - s.step * SUB;
        return into <= 0 ? 0.f : (float)((double)into / (double)(s.per * SUB));
    }

    // runs as many trial ticks as fit into this rendered frame
    template <class F>
    void drive(PlayLayer* pl, F&& runTick) {
        if (s.phase == Phase::Begin) {
            if (!restart(pl)) return;
            s.phase = Phase::Baseline;
            s.goal = s.end;
            s.run = s.rec;
            s.per = 0;
            return;
        }
        auto stopAt = std::chrono::steady_clock::now()
            + std::chrono::milliseconds(std::clamp(setting("count-work", 12), 1, 200));
        while (active() && std::chrono::steady_clock::now() < stopAt) {
            auto before = pl->m_gameState.m_currentProgress;
            runTick();
            auto now = (int64_t)pl->m_gameState.m_currentProgress;
            s.stall = pl->m_gameState.m_currentProgress == before ? s.stall + 1 : 0;
            if (s.dead) trialDone(pl, false);
            else if (s.complete || now >= s.goal) trialDone(pl, true);
            else if (s.stall > 600) finish(pl, "Counting stopped: the game is not advancing");
        }
    }

    inline std::string csv() {
        std::string out = "input,frame,player,type,window_frames,rounded,window_ms,early,late,note\n";
        for (auto const& r : rows) {
            out += fmt::format("{},{},{},{},{:.3f},{},{:.3f},{:.3f},{:.3f},{}\n",
                r.number, r.frame, r.p1 ? 1 : 2, r.down ? "click" : "release",
                r.window, r.needed ? shownText(r.window) : std::string("0"), r.window / 0.24,
                r.early, r.late, !r.needed ? "not needed" : r.over ? "12+" : r.capped ? "hit limit" : "");
        }
        return out;
    }

} // namespace gdbot::count
