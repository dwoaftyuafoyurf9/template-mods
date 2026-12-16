// GD Bot core: macro format, bot state, actions, import/export.  (Geode v6 / GD 2.2091)
#pragma once

#include <Geode/Geode.hpp>
#include <Geode/utils/async.hpp>
#include <asp/fs.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace gdbot {

    // Whatever path type Geode v6 uses (asp::fs::Path)
    using FsPath = std::remove_cvref_t<decltype(Mod::get()->getSaveDir())>;

    enum class Mode { Off, Record, Replay };

    inline constexpr uint32_t kMagic = 0x4D424447; // "GDBM"
    inline constexpr uint16_t kVersion = 4;
    inline constexpr uint8_t kFlagNoclip = 1;
    inline constexpr uint8_t kFlagEdited = 2; // edited in the macro editor (position correction off)

    struct Input {
        uint32_t frame = 0;
        uint8_t button = 1;
        bool down = false;
        bool p1 = true;
        uint8_t half = 0; // Click On Steps: input landed in the second half of the step
    };

    struct PState {
        double x = 0, y = 0, xVel = 0, yVel = 0;
        float rot = 0;
    };

    struct FrameRec {
        PState p1, p2;
    };

    // Inputs are stored on their exact absolute physics frame. Player state is sampled every
    // `stride` steps (stride 1 up to ~480 TPS) so macros at 6000 / 5M TPS stay a sane size.
    struct Macro {
        uint32_t levelID = 0;
        uint32_t startFrame = 0;
        float speed = 1.f;
        float tps = 240.f;
        uint32_t stride = 1;
        uint8_t flags = 0;
        std::vector<Input> inputs;
        std::vector<FrameRec> frames; // frames[i] = state after step (startFrame + i * stride)

        bool usedNoclip() const { return flags & kFlagNoclip; }
        uint32_t presses() const {
            return (uint32_t)std::count_if(inputs.begin(), inputs.end(), [](Input const& i) { return i.down; });
        }
        uint32_t releases() const {
            return (uint32_t)std::count_if(inputs.begin(), inputs.end(), [](Input const& i) { return !i.down; });
        }
        uint32_t endFrame() const { return startFrame + (uint32_t)frames.size() * stride; }
        bool hasSample(uint32_t f) const {
            return f >= startFrame && (f - startFrame) % stride == 0 && (f - startFrame) / stride < frames.size();
        }
        size_t firstInputAt(uint32_t f) const {
            return std::lower_bound(inputs.begin(), inputs.end(), f,
                [](Input const& i, uint32_t fr) { return i.frame < fr; }) - inputs.begin();
        }
        // We resume AT step f, so everything from f onward gets re-recorded.
        void truncate(uint32_t f) {
            if (f <= startFrame) {
                inputs.clear();
                frames.clear();
                startFrame = f;
                return;
            }
            inputs.resize(firstInputAt(f));
            size_t keep = (f - startFrame + stride - 1) / stride;
            if (frames.size() > keep) frames.resize(keep);
        }
    };

    inline uint32_t strideFor(float tps) {
        return std::max<uint32_t>(1, (uint32_t)std::lround(tps / 480.f));
    }

    // ---- tiny binary (de)serializer -------------------------------------------------
    struct Writer {
        std::vector<uint8_t> b;
        template <class T> void put(T v) {
            auto p = reinterpret_cast<uint8_t const*>(&v);
            b.insert(b.end(), p, p + sizeof(T));
        }
    };
    struct Reader {
        std::vector<uint8_t> const& b;
        size_t i = 0;
        bool ok = true;
        template <class T> T get() {
            T v{};
            if (i + sizeof(T) > b.size()) { ok = false; return v; }
            std::memcpy(&v, &b[i], sizeof(T));
            i += sizeof(T);
            return v;
        }
    };
    inline void putState(Writer& w, PState const& s) {
        w.put<double>(s.x); w.put<double>(s.y);
        w.put<double>(s.xVel); w.put<double>(s.yVel);
        w.put<float>(s.rot);
    }
    inline PState getState(Reader& r) {
        PState s;
        s.x = r.get<double>(); s.y = r.get<double>();
        s.xVel = r.get<double>(); s.yVel = r.get<double>();
        s.rot = r.get<float>();
        return s;
    }

    inline std::string cleanName(std::string n) {
        for (auto& c : n) {
            if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-')) c = '_';
        }
        if (n.empty()) n = "macro";
        return n;
    }

    // ---- speedhack (cached; settings are never read per frame) --------------------------
    inline std::atomic<float> g_speed{1.f};    // speed actually applied (1.0 unless the hack is on)
    inline std::atomic<float> g_speedVal{1.f}; // value set in the UI
    inline std::atomic<bool> g_speedOn{false};
    inline float clampSpeed(double s) { return (float)std::clamp(s, 0.05, 10.0); }
    inline void applySpeed() { g_speed = g_speedOn ? g_speedVal.load() : 1.f; }
    inline void setSpeed(float s) {
        s = clampSpeed(s);
        g_speedVal = s;
        (void)Mod::get()->setSettingValue<double>("speedhack", (double)s);
        applySpeed();
    }

    inline void note(std::string const& s, NotificationIcon icon = NotificationIcon::Info) {
        Notification::create(s, icon)->show();
    }

    // ---- global bot state -------------------------------------------------------------
    // ---- Frame Window Counter --------------------------------------------------------------
    // For every click / release of a loaded macro the bot shifts that input frame by frame,
    // forward then backward, and simulates the result until the player would die. The window is
    // (frames forward) + (frames backward) + 1 (the original frame).
    struct WinResult {
        uint32_t frame = 0;
        float x = 0, y = 0;
        int back = 0, fwd = 0;
        bool capped = false;   // the search hit its limit (shown as "N+")
        bool posSet = false;
        bool release = false;
        int total() const { return back + fwd + 1; }
    };

    struct WinState {
        bool requested = false;  // a count was started, waiting for the level to respawn
        bool active = false;     // counting: the game is driven by the bot
        bool trial = false;      // currently simulating a shifted input
        bool died = false;       // set by the destroyPlayer hook during a trial
        bool dirty = false;      // markers / counter need rebuilding
        bool showMarkers = true;
        bool showCounter = true;
        bool depthOn = false;    // Search Depth (off by default)
        int depth = 3;           // alignments tried per input when Search Depth is on (1-10)
        int cap = 30;            // hard limit of frames tested in each direction
        std::vector<WinResult> res;
        std::vector<Input> saved, trialIn;
        std::vector<size_t> clicks; // indices into `saved`
        std::deque<size_t> awaiting; // results still waiting for the player position
        size_t cur = 0;
        Ref<CheckpointObject> snap;
        uint32_t snapFrame = 0;
        int dir = 1, shift = 0, fwdOk = 0, backOk = 0;
        bool fwdCapped = false, backCapped = false;
        int align = 0, alignCount = 1;
        double frac = 1.0;       // alignment: how far the paired release follows the shifted click
        int bestTotal = 0, bestFwd = 0, bestBack = 0;
        bool bestCapped = false;
        uint32_t baseHorizon = 0, horizon = 0;
        int guard = 0;
        bool baseline = false;   // the unshifted macro is being checked first
        bool cube = false;       // the tested player is a cube (wait until it lands)
        uint32_t hardCap = 0;    // never wait longer than this for a landing
        uint32_t corrUntil = 0;  // position correction stays on in a trial until this frame (the shifted input)
        uint32_t deathFrame = 0; // frame of the last death seen in a trial
        uint32_t limit = 0xFFFFFFFFu; // trials are only judged up to where the original macro itself dies
        int skipped = 0;         // inputs skipped because the original macro dies there
        int deaths = 0, trials = 0; // diagnostics: deaths detected / trials run
        uint32_t lastProgress = 0;
        int stall = 0;           // consecutive steps where the frame counter did not move
        bool stuck = false;      // the game stopped advancing -> abort
    };

    struct Bot {
        // settings
        bool correction = true;
        double tolerance = 0.01;
        bool autosave = true;
        bool showStatus = false;
        // hacks (persisted)
        bool noclip = false;
        bool tpsOn = false;
        float tps = 240.f;
        bool acOn = false;
        bool acHold = true; // only click while the player holds the button
        double acHoldMs = 15.0;
        double acRelMs = 3.0;
        bool clickSteps = false;  // record/replay inputs with half-step precision
        WinState win;
        // frame stepper
        bool stepper = false;
        int stepReq = 0;          // ticks the stepper should run next
        bool halfTick = false;
        int stepSize = 5;         // how many ticks << and >> move
        struct Snap { Ref<CheckpointObject> cp; uint32_t frame = 0; };
        std::deque<Snap> snaps;   // state before each stepped tick, with its frame number
        // run state
        Mode mode = Mode::Off;
        Macro macro;
        std::string name = "macro1";
        std::string err;
        uint32_t levelID = 0;
        uint32_t stepFrame = 0;
        bool inStep = false;
        size_t cursor = 0;
        bool injecting = false;
        bool verifyStart = false;
        uint32_t corrections = 0;
        uint32_t lateInputs = 0;
        uint32_t sinceSave = 0;
        int lastCpCount = 0;
        bool respawnQueued = false;
        bool continueAfter = false; // Continue: replay to the end of the macro, then keep recording
        // autoclicker state
        bool acDown = false;
        bool acInject = false;
        bool userHeld = false;
        double acTimer = 0;

        static Bot& get() { static Bot b; return b; }

        float effectiveTps() const {
            if (mode == Mode::Replay) return macro.tps;
            return tpsOn ? tps : 240.f;
        }
        bool noclipNow() const {
            return noclip || (mode == Mode::Replay && macro.usedNoclip());
        }

        FsPath pathFor(std::string const& n) {
            auto dir = Mod::get()->getSaveDir() / "macros";
            (void)utils::file::createDirectoryAll(dir);
            return dir / (cleanName(n) + ".gdbm");
        }

        std::vector<std::string> listMacros() {
            std::vector<std::string> out;
            auto dir = Mod::get()->getSaveDir() / "macros";
            auto res = utils::file::readDirectory(dir);
            if (res.isErr()) return out;
            for (auto const& p : res.unwrap()) {
                auto ext = p.extension(); // std::optional<std::string_view> in v6
                if (!ext || (*ext != ".gdbm" && *ext != "gdbm")) continue;
                auto st = p.stem();
                if (st) out.push_back(std::string(*st));
            }
            std::sort(out.begin(), out.end());
            return out;
        }

        bool deleteMacro(std::string const& n) {
            return asp::fs::remove(pathFor(n)).isOk();
        }

        void loadHacks() {
            auto m = Mod::get();
            noclip = m->getSavedValue<bool>("noclip", false);
            tpsOn = m->getSavedValue<bool>("tps-on", false);
            tps = (float)m->getSavedValue<double>("tps", 240.0);
            acOn = m->getSavedValue<bool>("ac-on", false);
            acHold = m->getSavedValue<bool>("ac-hold-mode", true);
            acHoldMs = m->getSavedValue<double>("ac-hold-ms", 15.0);
            acRelMs = m->getSavedValue<double>("ac-rel-ms", 3.0);
            clickSteps = m->getSavedValue<bool>("click-steps", false);
            win.showMarkers = m->getSavedValue<bool>("win-markers", true);
            win.showCounter = m->getSavedValue<bool>("win-counter", true);
            win.depthOn = m->getSavedValue<bool>("win-depth-on", false);
            win.depth = std::clamp(m->getSavedValue<int>("win-depth", 3), 1, 10);
            stepSize = std::clamp(m->getSavedValue<int>("step-size", 5), 1, 1000);
        }

        void begin(GJGameLevel* level) {
            macro = Macro{};
            cursor = 0; corrections = 0; lateInputs = 0; stepFrame = 0; sinceSave = 0;
            inStep = false; injecting = false; verifyStart = false; respawnQueued = false;
            lastCpCount = 0; acDown = false; acInject = false; userHeld = false; acTimer = 0;
            continueAfter = false;

            loadHacks();
            stepper = false; stepReq = 0; snaps.clear();
            win.active = false; win.requested = false; win.trial = false; win.res.clear();
            win.awaiting.clear(); win.dirty = true;
            correction = Mod::get()->getSettingValue<bool>("correction");
            tolerance = Mod::get()->getSettingValue<double>("tolerance");
            autosave = Mod::get()->getSettingValue<bool>("autosave");
            showStatus = Mod::get()->getSettingValue<bool>("show-status");
            name = Mod::get()->getSettingValue<std::string>("macro-name");
            g_speedVal = clampSpeed(Mod::get()->getSettingValue<double>("speedhack"));
            g_speedOn = Mod::get()->getSavedValue<bool>("speed-on", false);
            applySpeed();
            levelID = level ? (uint32_t)level->m_levelID.value() : 0;

            auto m = Mod::get()->getSettingValue<std::string>("mode");
            mode = m == "Record" ? Mode::Record : (m == "Replay" ? Mode::Replay : Mode::Off);
            if (mode == Mode::Record) {
                startMacro();
            }
            else if (mode == Mode::Replay) {
                if (load(false)) verifyStart = true;
                else mode = Mode::Off;
            }
        }

        void startMacro() {
            macro = Macro{};
            macro.levelID = levelID;
            macro.speed = g_speed;
            macro.tps = tpsOn ? tps : 240.f;
            macro.stride = strideFor(macro.tps);
            macro.flags = noclip ? kFlagNoclip : 0;
        }

        // ---- (de)serialization ----
        std::vector<uint8_t> serialize(Macro const& m) const {
            Writer w;
            w.put<uint32_t>(kMagic);
            w.put<uint16_t>(kVersion);
            w.put<uint32_t>(m.levelID);
            w.put<uint32_t>(m.startFrame);
            w.put<float>(m.speed);
            w.put<float>(m.tps);
            w.put<uint32_t>(m.stride);
            w.put<uint8_t>(m.flags);
            w.put<uint32_t>(m.presses());
            w.put<uint32_t>(m.releases());
            w.put<uint32_t>((uint32_t)m.frames.size());
            w.put<uint32_t>((uint32_t)m.inputs.size());
            for (auto const& i : m.inputs) {
                w.put<uint32_t>(i.frame);
                w.put<uint8_t>(i.button);
                w.put<uint8_t>(i.down ? 1 : 0);
                w.put<uint8_t>(i.p1 ? 1 : 0);
                w.put<uint8_t>(i.half);
            }
            for (auto const& f : m.frames) {
                putState(w, f.p1);
                putState(w, f.p2);
            }
            return std::move(w.b);
        }

        static bool parse(std::vector<uint8_t> const& bytes, Macro& out, std::string& err) {
            Reader r{bytes};
            if (r.get<uint32_t>() != kMagic || r.get<uint16_t>() != kVersion) {
                err = "not a GDBot macro (or wrong version)";
                return false;
            }
            Macro m;
            m.levelID = r.get<uint32_t>();
            m.startFrame = r.get<uint32_t>();
            m.speed = r.get<float>();
            m.tps = r.get<float>();
            m.stride = std::max<uint32_t>(1, r.get<uint32_t>());
            m.flags = r.get<uint8_t>();
            uint32_t presses = r.get<uint32_t>();
            uint32_t releases = r.get<uint32_t>();
            uint32_t frameCount = r.get<uint32_t>();
            uint32_t inputCount = r.get<uint32_t>();
            if (!r.ok || inputCount > 100'000'000 || frameCount > 100'000'000) { err = "corrupt macro"; return false; }
            m.inputs.resize(inputCount);
            for (auto& i : m.inputs) {
                i.frame = r.get<uint32_t>();
                i.button = r.get<uint8_t>();
                i.down = r.get<uint8_t>() != 0;
                i.p1 = r.get<uint8_t>() != 0;
                i.half = r.get<uint8_t>();
            }
            m.frames.resize(frameCount);
            for (auto& f : m.frames) {
                f.p1 = getState(r);
                f.p2 = getState(r);
            }
            if (!r.ok) { err = "macro file truncated"; return false; }
            if (m.presses() != presses || m.releases() != releases) { err = "integrity check failed"; return false; }
            out = std::move(m);
            return true;
        }

        struct MacroInfo { bool ok = false; uint32_t levelID = 0, frames = 0, inputs = 0; float tps = 240.f; };

        // Reads just the header (cheap) so the macro list can show details per file.
        static MacroInfo peek(std::vector<uint8_t> const& bytes) {
            MacroInfo info;
            Reader r{bytes};
            if (r.get<uint32_t>() != kMagic || r.get<uint16_t>() != kVersion) return info;
            info.levelID = r.get<uint32_t>();
            r.get<uint32_t>(); // startFrame
            r.get<float>();    // speed
            info.tps = r.get<float>();
            r.get<uint32_t>(); // stride
            r.get<uint8_t>();  // flags
            r.get<uint32_t>(); // presses
            r.get<uint32_t>(); // releases
            info.frames = r.get<uint32_t>();
            info.inputs = r.get<uint32_t>();
            info.ok = r.ok;
            return info;
        }

        std::optional<std::vector<uint8_t>> readBytes(std::string const& n) {
            auto res = utils::file::readBinary(pathFor(n));
            if (res.isErr()) return std::nullopt;
            return res.unwrap();
        }

        bool save() {
            if (macro.frames.empty()) { err = "nothing to save"; return false; }
            macro.levelID = levelID;
            auto res = utils::file::writeBinary(pathFor(name), serialize(macro));
            if (res.isErr()) { err = "failed to write file"; return false; }
            return true;
        }

        // checkLevel=false lets the Macros tab load a macro for any level (replay re-checks)
        bool load(bool checkLevel) {
            auto bytes = readBytes(name);
            if (!bytes) { err = "macro file not found"; return false; }
            Macro m;
            if (!parse(*bytes, m, err)) return false;
            if (checkLevel && m.levelID != levelID) { err = "macro is for a different level"; return false; }
            macro = std::move(m);
            cursor = 0;
            return true;
        }

        void finish() {
            if (mode == Mode::Record && autosave && !macro.frames.empty()) {
                bool ok = save();
                note(ok ? "GDBot: macro saved" : "GDBot: autosave FAILED",
                    ok ? NotificationIcon::Success : NotificationIcon::Error);
            }
            else if (mode == Mode::Replay) {
                log::info("GDBot: replay finished, {} corrections, {} late inputs", corrections, lateInputs);
            }
        }
    };

    // ---- actions used by the UI --------------------------------------------------------
    namespace act {
        inline void resumeGame() {
            if (auto scene = CCDirector::get()->getRunningScene()) {
                if (auto p = scene->getChildByType<PauseLayer>(0)) p->onResume(nullptr);
            }
        }

        inline void stop() {
            auto& b = Bot::get();
            if (b.mode == Mode::Record && b.autosave && !b.macro.frames.empty()) b.save();
            b.mode = Mode::Off;
            b.injecting = false;
            b.continueAfter = false;
        }

        inline bool record() {
            auto pl = PlayLayer::get();
            if (!pl) return false;
            auto& b = Bot::get();
            if (b.mode == Mode::Record) { stop(); note("GDBot: recording stopped"); return false; }
            b.startMacro();
            b.cursor = 0; b.corrections = 0; b.sinceSave = 0;
            b.mode = Mode::Record;
            pl->resetLevel(); // respawns at the last checkpoint (or the start); macro begins there
            return true;
        }

        inline bool replay() {
            auto pl = PlayLayer::get();
            if (!pl) return false;
            auto& b = Bot::get();
            if (b.mode == Mode::Replay) { stop(); note("GDBot: replay stopped"); return false; }
            if (b.macro.frames.empty() && !b.load(false)) {
                note("GDBot: " + b.err, NotificationIcon::Error);
                return false;
            }
            if (b.macro.levelID != b.levelID) {
                note("GDBot: macro was recorded on another level - playing it anyway", NotificationIcon::Warning);
            }
            b.mode = Mode::Replay;
            b.cursor = 0; b.corrections = 0; b.lateInputs = 0;
            b.verifyStart = true;
            pl->resetLevel();
            return true;
        }

        // Continue: replays the macro from its start until it ends, then switches to recording so
        // you can keep botting from exactly where the macro stopped.
        inline bool cont() {
            auto pl = PlayLayer::get();
            if (!pl) return false;
            auto& b = Bot::get();
            if (b.mode == Mode::Record) { note("GDBot: already recording"); return false; }
            if (b.mode == Mode::Replay) {
                b.continueAfter = true;
                note("GDBot: will keep recording when the macro ends");
                return false;
            }
            if (b.macro.frames.empty() && !b.load(false)) return record(); // nothing saved yet: fresh recording
            if (b.macro.levelID != b.levelID) {
                note("GDBot: macro was recorded on another level - playing it anyway", NotificationIcon::Warning);
            }
            b.mode = Mode::Replay;
            b.continueAfter = true;
            b.cursor = 0; b.corrections = 0; b.lateInputs = 0;
            b.verifyStart = true;
            pl->resetLevel();
            return true;
        }

        inline void saveNow() {
            auto& b = Bot::get();
            if (b.save()) note("GDBot: saved " + b.name + ".gdbm", NotificationIcon::Success);
            else note("GDBot: " + b.err, NotificationIcon::Error);
        }

        inline void loadNamed(std::string const& n) {
            auto& b = Bot::get();
            b.name = n;
            (void)Mod::get()->setSettingValue<std::string>("macro-name", n);
            if (b.mode != Mode::Off) stop();
            if (b.load(false)) {
                note(fmt::format("GDBot: loaded {} ({} frames, {} TPS)", n, b.macro.frames.size(), b.macro.tps),
                    NotificationIcon::Success);
            }
            else note("GDBot: " + b.err, NotificationIcon::Error);
        }

        inline void clear() {
            auto& b = Bot::get();
            b.macro = Macro{};
            b.macro.levelID = b.levelID;
            b.cursor = 0; b.corrections = 0;
            note("GDBot: macro cleared");
        }

        inline void setNoclip(bool v) {
            auto& b = Bot::get();
            b.noclip = v;
            Mod::get()->setSavedValue<bool>("noclip", v);
            if (v && b.mode == Mode::Record) b.macro.flags |= kFlagNoclip;
        }

        // Frame Window Count: replay the loaded macro and measure the frame window of every click.
        inline bool countWindows() {
            auto pl = PlayLayer::get();
            if (!pl) return false;
            auto& b = Bot::get();
            if (b.mode != Mode::Off) { note("GDBot: press Disable first", NotificationIcon::Warning); return false; }
            if (b.macro.inputs.empty() && !b.load(false)) { note("GDBot: " + b.err, NotificationIcon::Error); return false; }
            bool any = false;
            for (auto const& i : b.macro.inputs) if (i.down && i.button == 1) any = true;
            if (!any) { note("GDBot: this macro has no clicks to count", NotificationIcon::Warning); return false; }
            b.win.res.clear();
            b.win.awaiting.clear();
            b.win.requested = true;
            b.win.active = false;
            b.win.trial = false;
            b.mode = Mode::Replay;
            b.continueAfter = false;
            b.cursor = 0; b.corrections = 0;
            b.verifyStart = true; // must respawn exactly on the macro's first frame
            pl->resetLevel();
            return true;
        }

        inline void cancelCount() {
            auto& b = Bot::get();
            auto& w = b.win;
            if (!w.active && !w.requested) return;
            if (w.active && !w.saved.empty()) b.macro.inputs = w.saved; // undo any trial edits
            w.active = false; w.requested = false; w.trial = false;
            w.snap = Ref<CheckpointObject>();
            if (b.mode == Mode::Replay) b.mode = Mode::Off;
            w.dirty = true;
            note("GDBot: counting stopped");
        }

        inline void clearWindows() {
            auto& w = Bot::get().win;
            w.res.clear();
            w.awaiting.clear();
            w.dirty = true;
            note("GDBot: frame window markers cleared");
        }

        // Frame stepper: go back n ticks by restoring the snapshot taken before that tick.
        inline void stepBack(int n = 1) {
            auto pl = PlayLayer::get();
            auto& b = Bot::get();
            if (!pl || !b.stepper) return;
            if (b.snaps.empty()) { note("GDBot: no earlier frame stored"); return; }
            n = std::clamp(n, 1, (int)b.snaps.size());
            for (int i = 1; i < n; i++) b.snaps.pop_back(); // skip straight to the n-th state back
            Bot::Snap snap = b.snaps.back();
            b.snaps.pop_back();
            pl->loadFromCheckpoint(snap.cp.data());
            // make sure the frame counter really is the stored one, so recording stays aligned
            pl->m_gameState.m_currentProgress = (decltype(pl->m_gameState.m_currentProgress))snap.frame;
            if (b.mode == Mode::Record) b.macro.truncate(snap.frame); // rewinds the recording too
            b.cursor = b.macro.firstInputAt(snap.frame);
            b.acDown = false; b.acTimer = 0;
            b.sinceSave = 0;
        }

        // ---- import / export through the OS file picker ----
        inline void exportMacro(std::string const& n) {
            auto& b = Bot::get();
            auto bytes = b.readBytes(n);
            if (!bytes) { note("GDBot: couldn't read " + n, NotificationIcon::Error); return; }
            utils::file::FilePickOptions opts;
            opts.defaultPath = b.pathFor(n);
            async::spawn(
                utils::file::pick(utils::file::PickMode::SaveFile, opts),
                [data = std::move(*bytes)](Result<std::optional<FsPath>> res) {
                    if (res.isErr()) { note("GDBot: export cancelled/failed", NotificationIcon::Error); return; }
                    auto opt = res.unwrap();
                    if (!opt) return; // user cancelled
                    auto w = utils::file::writeBinary(*opt, data);
                    note(w.isOk() ? "GDBot: macro exported" : "GDBot: export failed",
                        w.isOk() ? NotificationIcon::Success : NotificationIcon::Error);
                });
        }

        inline void importMacro(std::function<void()> done) {
            async::spawn(
                utils::file::pick(utils::file::PickMode::OpenFile, utils::file::FilePickOptions{}),
                [done](Result<std::optional<FsPath>> res) {
                    if (res.isErr()) { note("GDBot: import failed", NotificationIcon::Error); return; }
                    auto opt = res.unwrap();
                    if (!opt) return;
                    auto r = utils::file::readBinary(*opt);
                    if (r.isErr()) { note("GDBot: couldn't read that file", NotificationIcon::Error); return; }
                    std::vector<uint8_t> bytes = r.unwrap();
                    Macro m;
                    std::string err;
                    if (!Bot::parse(bytes, m, err)) { note("GDBot: " + err, NotificationIcon::Error); return; }

                    auto& b = Bot::get();
                    std::string stem = "imported";
                    if (auto s = opt->stem()) stem = std::string(*s);
                    stem = cleanName(stem);
                    auto existing = b.listMacros();
                    std::string nm = stem;
                    for (int i = 1; std::find(existing.begin(), existing.end(), nm) != existing.end(); i++) {
                        nm = fmt::format("{}_{}", stem, i);
                    }
                    auto w = utils::file::writeBinary(b.pathFor(nm), bytes);
                    note(w.isOk() ? "GDBot: imported as " + nm : "GDBot: import failed",
                        w.isOk() ? NotificationIcon::Success : NotificationIcon::Error);
                    if (w.isOk() && done) done();
                });
        }
    } // namespace act

} // namespace gdbot
