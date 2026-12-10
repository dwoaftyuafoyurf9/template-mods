// GD Bot for Geode v6.0.0 / Geometry Dash 2.2091
//
//  - Records every press/release with its exact physics frame, plus the full per-frame
//    player state (X/Y position, X velocity as per-step displacement, Y velocity, rotation).
//  - Replays by injecting inputs on exact frames, with optional drift correction.
//  - Can record starting from a practice checkpoint (macro remembers its start frame).
//  - Dying / restarting / removing a checkpoint truncates the macro to the real resume frame.
//  - Autosave: periodically while recording, on death, on level complete and on quit.
//  - In-level GUI panel (toggle with the "Bot" button, top-left). Speedhack defaults to 1x.

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace gdbot {

    enum class Mode { Off, Record, Replay };

    constexpr uint32_t kMagic = 0x4D424447; // "GDBM"
    constexpr uint16_t kVersion = 2;
    constexpr uint32_t kAutosaveEvery = 2400; // physics steps (~10 s at 240 TPS)

    struct Input {
        uint32_t frame = 0;
        uint8_t button = 1;
        bool down = false;
        bool p1 = true;
    };

    struct PState {
        double x = 0, y = 0, xVel = 0, yVel = 0;
        float rot = 0;
    };

    struct FrameRec {
        PState p1, p2;
    };

    struct Macro {
        uint32_t levelID = 0;
        uint32_t startFrame = 0;      // absolute frame number of frames[0]
        float speed = 1.f;
        std::vector<Input> inputs;    // absolute frame numbers
        std::vector<FrameRec> frames; // frames[i] = state AFTER physics step (startFrame + i)

        uint32_t presses() const {
            return (uint32_t)std::count_if(inputs.begin(), inputs.end(), [](Input const& i) { return i.down; });
        }
        uint32_t releases() const {
            return (uint32_t)std::count_if(inputs.begin(), inputs.end(), [](Input const& i) { return !i.down; });
        }
        uint32_t endFrame() const { return startFrame + (uint32_t)frames.size(); }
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
            if (endFrame() > f) frames.resize(f - startFrame);
        }
    };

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

    static void putState(Writer& w, PState const& s) {
        w.put<double>(s.x); w.put<double>(s.y);
        w.put<double>(s.xVel); w.put<double>(s.yVel);
        w.put<float>(s.rot);
    }
    static PState getState(Reader& r) {
        PState s;
        s.x = r.get<double>(); s.y = r.get<double>();
        s.xVel = r.get<double>(); s.yVel = r.get<double>();
        s.rot = r.get<float>();
        return s;
    }

    static std::string cleanName(std::string n) {
        for (auto& c : n) {
            if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-')) c = '_';
        }
        if (n.empty()) n = "macro";
        return n;
    }

    // Cached speedhack value (settings are never read per frame / per step)
    inline std::atomic<float> g_speed{1.f};

    static float clampSpeed(double s) {
        if (s < 0.05) s = 0.05;
        if (s > 10.0) s = 10.0;
        return (float)s;
    }

    static void setSpeed(float s) {
        s = clampSpeed(s);
        g_speed = s;
        (void)Mod::get()->setSettingValue<double>("speedhack", (double)s);
    }

    // ---- global bot state -------------------------------------------------------------
    struct Bot {
        bool correction = true;
        double tolerance = 0.01;
        bool autosave = true;
        bool showStatus = false; // in-level REC/PLAY text, hidden by default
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

        static Bot& get() { static Bot b; return b; }

        auto path() {
            auto dir = Mod::get()->getSaveDir() / "macros";
            (void)utils::file::createDirectoryAll(dir);
            return dir / (cleanName(name) + ".gdbm");
        }

        std::vector<std::string> listMacros() {
            std::vector<std::string> out;
            auto dir = Mod::get()->getSaveDir() / "macros";
            auto res = utils::file::readDirectory(dir);
            if (res.isErr()) return out;
            for (auto const& p : res.unwrap()) {
                if (p.extension().string() == ".gdbm") out.push_back(p.stem().string());
            }
            std::sort(out.begin(), out.end());
            return out;
        }

        bool deleteMacro(std::string const& n) {
            auto p = Mod::get()->getSaveDir() / "macros" / (cleanName(n) + ".gdbm");
            std::error_code ec;
            std::filesystem::remove(p, ec);
            return !ec;
        }

        void begin(GJGameLevel* level) {
            macro = Macro{};
            cursor = 0; corrections = 0; lateInputs = 0; stepFrame = 0; sinceSave = 0;
            inStep = false; injecting = false; verifyStart = false; respawnQueued = false;
            lastCpCount = 0;

            correction = Mod::get()->getSettingValue<bool>("correction");
            tolerance = Mod::get()->getSettingValue<double>("tolerance");
            autosave = Mod::get()->getSettingValue<bool>("autosave");
            showStatus = Mod::get()->getSettingValue<bool>("show-status");
            name = Mod::get()->getSettingValue<std::string>("macro-name");
            g_speed = clampSpeed(Mod::get()->getSettingValue<double>("speedhack"));
            levelID = level ? (uint32_t)level->m_levelID.value() : 0;

            auto m = Mod::get()->getSettingValue<std::string>("mode");
            mode = m == "Record" ? Mode::Record : (m == "Replay" ? Mode::Replay : Mode::Off);
            if (mode == Mode::Record) {
                macro.levelID = levelID;
                macro.speed = g_speed;
            }
            else if (mode == Mode::Replay) {
                if (load()) verifyStart = true;
                else mode = Mode::Off;
            }
        }

        bool save() {
            if (macro.frames.empty()) { err = "nothing to save"; return false; }
            macro.levelID = levelID;
            Writer w;
            w.put<uint32_t>(kMagic);
            w.put<uint16_t>(kVersion);
            w.put<uint32_t>(macro.levelID);
            w.put<uint32_t>(macro.startFrame);
            w.put<float>(macro.speed);
            w.put<uint32_t>(macro.presses());
            w.put<uint32_t>(macro.releases());
            w.put<uint32_t>((uint32_t)macro.frames.size());
            w.put<uint32_t>((uint32_t)macro.inputs.size());
            for (auto const& i : macro.inputs) {
                w.put<uint32_t>(i.frame);
                w.put<uint8_t>(i.button);
                w.put<uint8_t>(i.down ? 1 : 0);
                w.put<uint8_t>(i.p1 ? 1 : 0);
            }
            for (auto const& f : macro.frames) {
                putState(w, f.p1);
                putState(w, f.p2);
            }
            auto res = utils::file::writeBinary(path(), w.b);
            if (res.isErr()) { err = "failed to write file"; return false; }
            return true;
        }

        bool load() {
            auto res = utils::file::readBinary(path());
            if (res.isErr()) { err = "macro file not found"; return false; }
            auto const& bytes = res.unwrap();
            Reader r{bytes};
            if (r.get<uint32_t>() != kMagic || r.get<uint16_t>() != kVersion) {
                err = "bad macro header/version";
                return false;
            }
            Macro m;
            m.levelID = r.get<uint32_t>();
            m.startFrame = r.get<uint32_t>();
            m.speed = r.get<float>();
            uint32_t presses = r.get<uint32_t>();
            uint32_t releases = r.get<uint32_t>();
            uint32_t frameCount = r.get<uint32_t>();
            uint32_t inputCount = r.get<uint32_t>();
            if (!r.ok || inputCount > 50'000'000 || frameCount > 100'000'000) { err = "corrupt macro"; return false; }
            m.inputs.resize(inputCount);
            for (auto& i : m.inputs) {
                i.frame = r.get<uint32_t>();
                i.button = r.get<uint8_t>();
                i.down = r.get<uint8_t>() != 0;
                i.p1 = r.get<uint8_t>() != 0;
            }
            m.frames.resize(frameCount);
            for (auto& f : m.frames) {
                f.p1 = getState(r);
                f.p2 = getState(r);
            }
            if (!r.ok) { err = "macro file truncated"; return false; }
            if (m.presses() != presses || m.releases() != releases) { err = "integrity check failed"; return false; }
            if (m.levelID != levelID) { err = "macro is for a different level"; return false; }
            macro = std::move(m);
            cursor = 0;
            return true;
        }

        // level complete / quit
        void finish() {
            if (mode == Mode::Record && autosave && !macro.frames.empty()) {
                bool ok = save();
                Notification::create(ok ? "GDBot: macro saved" : "GDBot: autosave FAILED",
                    ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
            }
            else if (mode == Mode::Replay) {
                log::info("GDBot: replay finished, {} corrections, {} late inputs", corrections, lateInputs);
            }
        }
    };

    static bool isActive(GJBaseGameLayer* gl) {
        auto pl = PlayLayer::get();
        return pl && static_cast<GJBaseGameLayer*>(pl) == gl && Bot::get().mode != Mode::Off;
    }

    static PState capture(PlayerObject* p) {
        PState s;
        if (!p) return s;
        s.x = p->getPositionX();
        s.y = p->getPositionY();
        s.xVel = 0; // filled by caller as per-step X displacement
        s.yVel = p->m_yVelocity;
        s.rot = p->getRotation();
        return s;
    }

    static bool correct(PlayerObject* p, PState const& t, double tol) {
        if (!p) return false;
        double dx = std::fabs(p->getPositionX() - t.x);
        double dy = std::fabs(p->getPositionY() - t.y);
        if (dx <= tol && dy <= tol) return false;
        p->setPosition(ccp((float)t.x, (float)t.y));
        p->m_yVelocity = t.yVel;
        p->setRotation(t.rot);
        return true;
    }

} // namespace gdbot

using gdbot::Bot;
using gdbot::Mode;

// ---------------------------------------------------------------------------------------
// Physics step hook
// VERIFY: signatures against the 2.2091 bindings (these match your build log).
// ---------------------------------------------------------------------------------------
class $modify(BotGameLayer, GJBaseGameLayer) {
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& b = Bot::get();
        if (!gdbot::isActive(this) || m_player1->m_isDead) {
            return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        }

        // Checkpoint removal detection: count drops -> respawn at the checkpoint we fall back
        // to; resetLevel (PlayLayer hook) truncates the macro to the real resume frame.
        if (b.mode == Mode::Record) {
            auto pl = PlayLayer::get();
            if (pl && pl->m_checkpointArray) {
                int cnt = (int)pl->m_checkpointArray->count();
                if (cnt < b.lastCpCount && pl->m_isPracticeMode && !b.respawnQueued) {
                    b.respawnQueued = true;
                    Loader::get()->queueInMainThread([] {
                        if (auto p = PlayLayer::get()) p->resetLevel();
                        Bot::get().respawnQueued = false;
                    });
                }
                b.lastCpCount = cnt;
            }
        }

        b.stepFrame = (uint32_t)m_gameState.m_currentProgress;
        b.inStep = true;

        if (b.mode == Mode::Replay) {
            auto& in = b.macro.inputs;
            while (b.cursor < in.size() && in[b.cursor].frame <= b.stepFrame) {
                auto const& i = in[b.cursor++];
                if (i.frame < b.stepFrame) b.lateInputs++;
                b.injecting = true;
                static_cast<GJBaseGameLayer*>(this)->handleButton(i.down, i.button, i.p1);
                b.injecting = false;
            }
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (b.mode == Mode::Record) {
            auto& m = b.macro;
            auto& fr = m.frames;
            if (fr.empty()) m.startFrame = b.stepFrame; // first frame of this recording
            if (b.stepFrame >= m.startFrame) {
                size_t idx = b.stepFrame - m.startFrame;
                if (fr.size() > idx) fr.resize(idx);
                gdbot::FrameRec rec;
                rec.p1 = gdbot::capture(m_player1);
                rec.p2 = gdbot::capture(m_player2);
                if (!fr.empty()) {
                    rec.p1.xVel = rec.p1.x - fr.back().p1.x;
                    rec.p2.xVel = rec.p2.x - fr.back().p2.x;
                }
                while (fr.size() < idx) fr.push_back(rec); // never leave a hole
                fr.push_back(rec);
            }
            if (b.autosave && ++b.sinceSave >= gdbot::kAutosaveEvery) {
                b.sinceSave = 0;
                b.save();
            }
        }
        else if (b.mode == Mode::Replay && b.correction
                 && b.stepFrame >= b.macro.startFrame && b.stepFrame < b.macro.endFrame()) {
            auto const& t = b.macro.frames[b.stepFrame - b.macro.startFrame];
            if (gdbot::correct(m_player1, t.p1, b.tolerance)) b.corrections++;
            if (m_gameState.m_isDualMode && gdbot::correct(m_player2, t.p2, b.tolerance)) b.corrections++;
        }

        b.inStep = false;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto& b = Bot::get();
        if (!gdbot::isActive(this)) {
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }
        uint32_t frame = b.inStep ? b.stepFrame : (uint32_t)m_gameState.m_currentProgress;

        if (b.mode == Mode::Replay && !b.injecting
            && frame >= b.macro.startFrame && frame < b.macro.endFrame()) {
            return; // block real input while the macro is driving
        }
        if (b.mode == Mode::Record && !b.injecting) {
            gdbot::Input i;
            i.frame = frame;
            i.button = (uint8_t)button;
            i.down = down;
            i.p1 = isPlayer1;
            b.macro.inputs.push_back(i);
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

// ---------------------------------------------------------------------------------------
// Level lifecycle + GUI
// ---------------------------------------------------------------------------------------
class $modify(BotPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* mini = nullptr;
    };

    // ---- actions ---------------------------------------------------------------------
    static void note(std::string const& s, NotificationIcon icon = NotificationIcon::Info) {
        Notification::create(s, icon)->show();
    }

    static void stopBot() {
        auto& b = Bot::get();
        if (b.mode == Mode::Record && b.autosave && !b.macro.frames.empty()) b.save();
        b.mode = Mode::Off;
        b.injecting = false;
    }

    static void doRecord() {
        auto pl = PlayLayer::get();
        if (!pl) return;
        auto& b = Bot::get();
        if (b.mode == Mode::Record) { stopBot(); note("GDBot: recording stopped"); return; }
        b.macro = gdbot::Macro{};
        b.macro.levelID = b.levelID;
        b.macro.speed = gdbot::g_speed;
        b.cursor = 0; b.corrections = 0; b.sinceSave = 0;
        b.mode = Mode::Record;
        pl->resetLevel(); // respawns at the last checkpoint (or the start); macro begins there
    }

    static void doReplay() {
        auto pl = PlayLayer::get();
        if (!pl) return;
        auto& b = Bot::get();
        if (b.mode == Mode::Replay) { stopBot(); note("GDBot: replay stopped"); return; }
        if (b.macro.frames.empty() || b.macro.levelID != b.levelID) {
            if (!b.load()) { note("GDBot: " + b.err, NotificationIcon::Error); return; }
        }
        b.mode = Mode::Replay;
        b.cursor = 0; b.corrections = 0; b.lateInputs = 0;
        b.verifyStart = true;
        pl->resetLevel();
    }

    static void doContinue() {
        auto pl = PlayLayer::get();
        if (!pl) return;
        auto& b = Bot::get();
        if (b.macro.frames.empty()) { doRecord(); return; }
        uint32_t cur = (uint32_t)pl->m_gameState.m_currentProgress;
        if (cur < b.macro.startFrame || cur > b.macro.endFrame()) {
            note("GDBot: you're outside the recorded frames", NotificationIcon::Warning);
            return;
        }
        b.macro.truncate(cur); // keep everything before this frame, record from here
        b.cursor = b.macro.inputs.size();
        b.sinceSave = 0;
        b.mode = Mode::Record;
        note("GDBot: continuing recording");
    }

    static void doSave() {
        auto& b = Bot::get();
        if (b.save()) note("GDBot: saved " + b.name + ".gdbm", NotificationIcon::Success);
        else note("GDBot: " + b.err, NotificationIcon::Error);
    }

    static void doLoad() {
        auto& b = Bot::get();
        if (b.load()) note(fmt::format("GDBot: loaded {} frames", b.macro.frames.size()), NotificationIcon::Success);
        else note("GDBot: " + b.err, NotificationIcon::Error);
    }

    static void doClear() {
        auto& b = Bot::get();
        b.macro = gdbot::Macro{};
        b.macro.levelID = b.levelID;
        b.cursor = 0; b.corrections = 0;
        note("GDBot: macro cleared");
    }

    // ---- tiny in-level status text (the full GUI lives in the pause menu) -----------------
    void buildMini() {
        auto win = CCDirector::get()->getWinSize();
        auto l = CCLabelBMFont::create("", "chatFont.fnt");
        l->setScale(0.55f);
        l->setAnchorPoint({0, 0.5f});
        l->setPosition({6.f, win.height - 12.f});
        l->setZOrder(1000);
        m_fields->mini = l;
        this->addChild(l);
        this->schedule(schedule_selector(BotPlayLayer::updateMini), 0.1f);
    }

    void updateMini(float) {
        auto& b = Bot::get();
        m_fields->mini->setString((!b.showStatus || b.mode == Mode::Off) ? "" :
            fmt::format("{} {}", b.mode == Mode::Record ? "REC" : "PLAY",
                (uint32_t)m_gameState.m_currentProgress).c_str());
    }

    // ---- lifecycle ----------------------------------------------------------------------
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        Bot::get().begin(level); // before init so the first resetLevel sees the right state
        if (!PlayLayer::init(level, dontCreateObjects)) {
            Bot::get().mode = Mode::Off;
            return false;
        }
        this->buildMini();
        return true;
    }

    // Every respawn lands on a specific physics frame. Read it AFTER the original ran.
    void resetLevel() {
        PlayLayer::resetLevel();
        auto& b = Bot::get();
        if (b.mode == Mode::Off) return;
        uint32_t resume = (uint32_t)m_gameState.m_currentProgress;

        if (b.mode == Mode::Record) {
            b.macro.truncate(resume);
            if (b.autosave && !b.macro.frames.empty()) b.save(); // autosave on every respawn
        }
        else if (b.mode == Mode::Replay && b.verifyStart) {
            b.verifyStart = false;
            if (resume != b.macro.startFrame) {
                Notification::create(fmt::format(
                    "GDBot: macro starts at frame {} but you respawned at {}. Restart from the same checkpoint/start.",
                    b.macro.startFrame, resume), NotificationIcon::Warning)->show();
                b.mode = Mode::Off;
            }
        }
        b.cursor = b.macro.firstInputAt(resume);
        b.stepFrame = resume;
        b.lastCpCount = m_checkpointArray ? (int)m_checkpointArray->count() : 0;
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        Bot::get().finish();
    }

    void onQuit() {
        Bot::get().finish();
        Bot::get().mode = Mode::Off;
        PlayLayer::onQuit();
    }
};

// ---------------------------------------------------------------------------------------
// Pause menu GUI: a "Bot" button in the pause menu opens the panel.
// VERIFY: PauseLayer::customSetup / onResume exist in the 2.2091 bindings.
// ---------------------------------------------------------------------------------------
class $modify(BotPauseLayer, PauseLayer) {
    struct Fields {
        CCNode* panel = nullptr;
        CCLabelBMFont* title = nullptr;
        CCLabelBMFont* actions = nullptr;
        CCLabelBMFont* frame = nullptr;
        CCLabelBMFont* speedInfo = nullptr;
        geode::TextInput* nameInput = nullptr;
        geode::TextInput* speedInput = nullptr;
        CCNode* listNode = nullptr;
        CCNode* listContent = nullptr;
        CCMenu* mainMenu = nullptr;
        ButtonSprite* hudSpr = nullptr;
        int page = 0;
        std::string pendingDelete;
    };

    static constexpr int kPrio = -700;

    void showList(bool v) {
        auto f = m_fields.self();
        if (v) { f->pendingDelete.clear(); rebuildList(); }
        f->listNode->setVisible(v);
        f->mainMenu->setEnabled(!v);
        bool open = !v && f->panel->isVisible();
        f->nameInput->setEnabled(open);
        f->speedInput->setEnabled(open);
    }

    // Rebuilding removes the node whose button was just pressed, so callers defer it.
    void rebuildListLater() {
        Ref<BotPauseLayer> self = this;
        Loader::get()->queueInMainThread([self] { self->rebuildList(); });
    }

    void rebuildList() {
        auto f = m_fields.self();
        auto& b = Bot::get();
        f->listContent->removeAllChildren();
        auto names = b.listMacros();
        constexpr int kPer = 5;
        int pages = std::max(1, (int)((names.size() + kPer - 1) / kPer));
        if (f->page >= pages) f->page = pages - 1;
        if (f->page < 0) f->page = 0;

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setTouchPriority(kPrio);
        f->listContent->addChild(menu);

        auto title = CCLabelBMFont::create("MACROS", "bigFont.fnt");
        title->setScale(0.6f);
        title->setAnchorPoint({0, 0.5f});
        title->setPosition({16.f, 212.f});
        title->setColor({235, 245, 235});
        f->listContent->addChild(title);

        if (names.empty()) {
            auto e = CCLabelBMFont::create("no macros saved yet", "chatFont.fnt");
            e->setScale(0.7f);
            e->setPosition({180.f, 120.f});
            e->setColor({150, 175, 150});
            f->listContent->addChild(e);
        }

        for (int i = 0; i < kPer; i++) {
            size_t idx = (size_t)f->page * kPer + i;
            if (idx >= names.size()) break;
            std::string name = names[idx];
            float y = 184.f - i * 30.f;

            auto selSpr = ButtonSprite::create(name.c_str(), 200, true, "bigFont.fnt",
                name == b.name ? "GJ_button_01.png" : "GJ_button_04.png", 24.f, 0.5f);
            auto sel = CCMenuItemExt::createSpriteExtra(selSpr, [this, name](CCMenuItemSpriteExtra*) {
                Bot::get().name = name;
                (void)Mod::get()->setSettingValue<std::string>("macro-name", name);
                m_fields->nameInput->setString(name);
                m_fields->pendingDelete.clear();
                rebuildListLater();
            });
            sel->setPosition({130.f, y});
            menu->addChild(sel);

            bool pending = f->pendingDelete == name;
            auto delSpr = ButtonSprite::create(pending ? "Sure?" : "Delete", 80, true, "bigFont.fnt",
                "GJ_button_02.png", 24.f, 0.5f);
            auto del = CCMenuItemExt::createSpriteExtra(delSpr, [this, name](CCMenuItemSpriteExtra*) {
                auto fl = m_fields.self();
                if (fl->pendingDelete == name) {
                    bool ok = Bot::get().deleteMacro(name);
                    fl->pendingDelete.clear();
                    BotPlayLayer::note(ok ? "GDBot: deleted " + name : "GDBot: couldn't delete " + name,
                        ok ? NotificationIcon::Success : NotificationIcon::Error);
                }
                else {
                    fl->pendingDelete = name; // tap again to confirm
                }
                rebuildListLater();
            });
            del->setPosition({300.f, y});
            menu->addChild(del);
        }

        auto prevSpr = ButtonSprite::create("<", 36, true, "bigFont.fnt", "GJ_button_04.png", 24.f, 0.55f);
        auto prev = CCMenuItemExt::createSpriteExtra(prevSpr, [this](CCMenuItemSpriteExtra*) {
            m_fields->page--; m_fields->pendingDelete.clear(); rebuildListLater();
        });
        prev->setPosition({120.f, 30.f});
        menu->addChild(prev);
        auto nextSpr = ButtonSprite::create(">", 36, true, "bigFont.fnt", "GJ_button_04.png", 24.f, 0.55f);
        auto next = CCMenuItemExt::createSpriteExtra(nextSpr, [this](CCMenuItemSpriteExtra*) {
            m_fields->page++; m_fields->pendingDelete.clear(); rebuildListLater();
        });
        next->setPosition({240.f, 30.f});
        menu->addChild(next);
        auto pg = CCLabelBMFont::create(fmt::format("{}/{}", f->page + 1, pages).c_str(), "bigFont.fnt");
        pg->setScale(0.4f);
        pg->setPosition({180.f, 30.f});
        pg->setColor({235, 245, 235});
        f->listContent->addChild(pg);

        auto backSpr = ButtonSprite::create("Back", 70, true, "bigFont.fnt", "GJ_button_01.png", 24.f, 0.5f);
        auto back = CCMenuItemExt::createSpriteExtra(backSpr, [this](CCMenuItemSpriteExtra*) {
            Ref<BotPauseLayer> self = this;
            Loader::get()->queueInMainThread([self] { self->showList(false); });
        });
        back->setPosition({312.f, 30.f});
        menu->addChild(back);
    }

    void customSetup() {
        PauseLayer::customSetup();
        if (!PlayLayer::get()) return; // e.g. editor playtest pause
        this->buildBotPanel();
    }

    void buildBotPanel() {
        auto win = CCDirector::get()->getWinSize();
        auto f = m_fields.self();
        auto& b = Bot::get();

        // --- "Bot" button in the pause menu ---
        auto togSpr = ButtonSprite::create("Bot", 50, true, "bigFont.fnt", "GJ_button_01.png", 28.f, 0.6f);
        auto togItem = CCMenuItemExt::createSpriteExtra(togSpr, [this](CCMenuItemSpriteExtra*) {
            auto fl = m_fields.self();
            bool v = !fl->panel->isVisible();
            fl->panel->setVisible(v);
            fl->listNode->setVisible(false);
            fl->mainMenu->setEnabled(true);
            fl->nameInput->setEnabled(v);
            fl->speedInput->setEnabled(v);
        });
        if (auto side = this->getChildByID("right-button-menu")) {
            side->addChild(togItem);
            side->updateLayout();
        }
        else {
            auto m = CCMenu::create();
            m->setPosition({win.width - 40.f, 40.f});
            m->setTouchPriority(kPrio);
            m->addChild(togItem);
            this->addChild(m);
        }

        // --- panel ---
        auto panel = CCNode::create();
        panel->setContentSize({360.f, 232.f});
        panel->setAnchorPoint({0.5f, 0.5f});
        panel->setPosition({win.width / 2, win.height / 2});
        panel->setZOrder(100);
        panel->setVisible(false);
        f->panel = panel;

        auto bg = CCScale9Sprite::create("square02b_001.png");
        bg->setContentSize({360.f, 232.f});
        bg->setColor({18, 30, 20});
        bg->setOpacity(245);
        bg->setPosition({180.f, 116.f});
        panel->addChild(bg);

        auto label = [&](char const* text, char const* font, float scale, CCPoint pos, CCPoint anchor, ccColor3B col) {
            auto l = CCLabelBMFont::create(text, font);
            l->setScale(scale);
            l->setAnchorPoint(anchor);
            l->setPosition(pos);
            l->setColor(col);
            panel->addChild(l);
            return l;
        };
        ccColor3B dim{150, 175, 150};
        ccColor3B white{235, 245, 235};

        f->title = label("RECORD", "bigFont.fnt", 0.6f, {16.f, 212.f}, {0, 0.5f}, white);
        label("RECORD & MACRO", "bigFont.fnt", 0.3f, {16.f, 190.f}, {0, 0.5f}, dim);

        f->nameInput = geode::TextInput::create(200.f, "macro name", "chatFont.fnt");
        f->nameInput->setPosition({126.f, 166.f});
        f->nameInput->setString(b.name);
        f->nameInput->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
        f->nameInput->setCallback([](std::string const& s) {
            Bot::get().name = s;
            (void)Mod::get()->setSettingValue<std::string>("macro-name", s);
        });
        f->nameInput->setEnabled(false);
        if (auto in = f->nameInput->getInputNode()) in->setTouchPriority(kPrio - 1);
        panel->addChild(f->nameInput);
        label(".gdbm", "chatFont.fnt", 0.6f, {236.f, 166.f}, {0, 0.5f}, dim);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setTouchPriority(kPrio);
        panel->addChild(menu);

        f->mainMenu = menu;
        auto addBtn = [&](char const* text, char const* tex, float x, float y, std::function<void()> fn, int w = 92) {
            auto spr = ButtonSprite::create(text, w, true, "bigFont.fnt", tex, 26.f, 0.55f);
            auto item = CCMenuItemExt::createSpriteExtra(spr, [fn](CCMenuItemSpriteExtra*) { fn(); });
            item->setPosition({x, y});
            menu->addChild(item);
            return spr;
        };
        // Record/Replay/Continue close the pause menu so the run starts immediately.
        addBtn("Record",   "GJ_button_01.png", 66.f,  132.f, [this] { BotPlayLayer::doRecord();   this->onResume(nullptr); });
        addBtn("Replay",   "GJ_button_01.png", 180.f, 132.f, [this] { BotPlayLayer::doReplay();   this->onResume(nullptr); });
        addBtn("Continue", "GJ_button_01.png", 294.f, 132.f, [this] { BotPlayLayer::doContinue(); this->onResume(nullptr); });
        addBtn("Save",     "GJ_button_04.png", 66.f,  100.f, [] { BotPlayLayer::doSave(); });
        addBtn("Load",     "GJ_button_04.png", 180.f, 100.f, [] { BotPlayLayer::doLoad(); });
        addBtn("Clear",    "GJ_button_04.png", 294.f, 100.f, [] { BotPlayLayer::doClear(); });
        addBtn("List",     "GJ_button_04.png", 322.f, 166.f, [this] { this->showList(true); }, 56);
        f->hudSpr = addBtn("HUD", "GJ_button_04.png", 330.f, 16.f, [] {
            auto& bb = Bot::get();
            bb.showStatus = !bb.showStatus;
            (void)Mod::get()->setSettingValue<bool>("show-status", bb.showStatus);
        }, 50);

        auto strip = CCScale9Sprite::create("square02b_001.png");
        strip->setContentSize({328.f, 38.f});
        strip->setColor({10, 18, 12});
        strip->setOpacity(200);
        strip->setPosition({180.f, 66.f});
        panel->addChild(strip);
        label("ACTIONS", "bigFont.fnt", 0.28f, {96.f, 76.f}, {0.5f, 0.5f}, dim);
        label("FRAME",   "bigFont.fnt", 0.28f, {264.f, 76.f}, {0.5f, 0.5f}, dim);
        f->actions = label("0", "bigFont.fnt", 0.4f, {96.f, 58.f}, {0.5f, 0.5f}, white);
        f->frame   = label("0", "bigFont.fnt", 0.4f, {264.f, 58.f}, {0.5f, 0.5f}, white);

        label("PHYSICS", "bigFont.fnt", 0.3f, {16.f, 36.f}, {0, 0.5f}, dim);
        label("SPEED", "bigFont.fnt", 0.32f, {16.f, 16.f}, {0, 0.5f}, white);
        f->speedInput = geode::TextInput::create(70.f, "1.00", "chatFont.fnt");
        f->speedInput->setPosition({112.f, 16.f});
        f->speedInput->setFilter("0123456789.");
        f->speedInput->setString(fmt::format("{:.2f}", gdbot::g_speed.load()));
        f->speedInput->setCallback([](std::string const& s) {
            char* end = nullptr;
            float v = std::strtof(s.c_str(), &end);
            if (end != s.c_str() && v >= 0.05f && v <= 10.f) gdbot::setSpeed(v);
        });
        f->speedInput->setEnabled(false);
        if (auto in = f->speedInput->getInputNode()) in->setTouchPriority(kPrio - 1);
        panel->addChild(f->speedInput);
        label("x", "bigFont.fnt", 0.35f, {152.f, 16.f}, {0, 0.5f}, dim);

        auto resetSpr = ButtonSprite::create("1x", 40, true, "bigFont.fnt", "GJ_button_04.png", 22.f, 0.5f);
        auto resetItem = CCMenuItemExt::createSpriteExtra(resetSpr, [this](CCMenuItemSpriteExtra*) {
            gdbot::setSpeed(1.f);
            m_fields->speedInput->setString("1.00");
        });
        resetItem->setPosition({190.f, 16.f});
        menu->addChild(resetItem);
        f->speedInfo = label("", "chatFont.fnt", 0.55f, {220.f, 16.f}, {0, 0.5f}, dim);

        // macro list overlay (opened with the "List" button)
        auto listNode = CCNode::create();
        listNode->setContentSize({360.f, 232.f});
        listNode->setPosition({0, 0});
        listNode->setZOrder(10);
        listNode->setVisible(false);
        auto lbg = CCScale9Sprite::create("square02b_001.png");
        lbg->setContentSize({360.f, 232.f});
        lbg->setColor({18, 30, 20});
        lbg->setOpacity(255);
        lbg->setPosition({180.f, 116.f});
        listNode->addChild(lbg);
        auto content = CCNode::create();
        content->setPosition({0, 0});
        listNode->addChild(content);
        f->listNode = listNode;
        f->listContent = content;
        panel->addChild(listNode);

        this->addChild(panel);
        this->schedule(schedule_selector(BotPauseLayer::updateBotUI), 0.1f);
        this->updateBotUI(0.f);
    }

    void updateBotUI(float) {
        auto f = m_fields.self();
        auto pl = PlayLayer::get();
        if (!f->title || !pl) return;
        auto& b = Bot::get();
        f->title->setString(b.mode == Mode::Record ? "RECORDING" : (b.mode == Mode::Replay ? "REPLAYING" : "RECORD"));
        f->title->setColor(b.mode == Mode::Record ? ccColor3B{255, 110, 110}
                         : b.mode == Mode::Replay ? ccColor3B{140, 255, 150} : ccColor3B{235, 245, 235});
        f->actions->setString(fmt::format("{}", b.macro.presses() + b.macro.releases()).c_str());
        f->frame->setString(fmt::format("{}", (uint32_t)pl->m_gameState.m_currentProgress).c_str());
        f->speedInfo->setString(fmt::format("now {:.2f}x", gdbot::g_speed.load()).c_str());
        if (f->hudSpr) f->hudSpr->setColor(b.showStatus ? ccColor3B{255, 255, 255} : ccColor3B{110, 110, 110});
    }
};

// ---------------------------------------------------------------------------------------
// Speedhack (cached value; 1.0 = untouched)
// ---------------------------------------------------------------------------------------
class $modify(BotScheduler, CCScheduler) {
    void update(float dt) {
        float s = gdbot::g_speed;
        if (s == 1.f) return CCScheduler::update(dt);
        CCScheduler::update(dt * s);
    }
};
