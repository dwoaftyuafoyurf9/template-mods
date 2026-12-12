// GD Bot for Geode v6.0.0 / Geometry Dash 2.2091 -- hooks
//
//  - frame-exact macro recorder / replayer (see bot.hpp)
//  - autoclicker, noclip, TPS bypass, speedhack
//  - GUI lives in popup.hpp, opened from the bottom-left button of the pause menu
//
// VERIFY against your bindings if the build complains: processCommands (3 args),
// handleButton(bool,int,bool), getModifiedDelta(float), m_extraDelta, destroyPlayer.

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/PauseLayer.hpp>

#include "bot.hpp"
#include "popup.hpp"

using gdbot::Bot;
using gdbot::Mode;

static bool inPlay(GJBaseGameLayer* gl) {
    auto pl = PlayLayer::get();
    return pl && static_cast<GJBaseGameLayer*>(pl) == gl;
}

static gdbot::PState capturePlayer(PlayerObject* p) {
    gdbot::PState s;
    if (!p) return s;
    s.x = p->getPositionX();
    s.y = p->getPositionY();
    s.yVel = p->m_yVelocity;
    s.rot = p->getRotation();
    return s;
}

static bool correctPlayer(PlayerObject* p, gdbot::PState const& t, double tol) {
    if (!p) return false;
    double dx = std::fabs(p->getPositionX() - t.x);
    double dy = std::fabs(p->getPositionY() - t.y);
    if (dx <= tol && dy <= tol) return false;
    p->setPosition(ccp((float)t.x, (float)t.y));
    p->m_yVelocity = t.yVel;
    p->setRotation(t.rot);
    return true;
}

// ---------------------------------------------------------------------------------------
// Physics step, input hook, TPS bypass
// ---------------------------------------------------------------------------------------
class $modify(BotGameLayer, GJBaseGameLayer) {

    // Autoclicker: runs in simulated time (1000/TPS ms per physics step). Down/up durations
    // shorter than one step collapse into the net state change for that step.
    void stepAutoclicker() {
        auto& b = Bot::get();
        auto gl = static_cast<GJBaseGameLayer*>(this);

        bool active = b.acOn && b.mode != Mode::Replay && (!b.acHold || b.userHeld);
        if (!active) {
            if (b.acDown) {
                b.acDown = false;
                b.acInject = true;
                gl->handleButton(false, 1, true);
                b.acInject = false;
            }
            b.acTimer = 0;
            return;
        }

        double stepMs = 1000.0 / std::max(1.f, b.effectiveTps());
        bool down = b.acDown;
        double timer = b.acTimer + stepMs;
        for (int guard = 0; guard < 16; guard++) {
            double dur = down ? b.acHoldMs : b.acRelMs;
            if (timer < dur) break;
            timer -= dur;
            down = !down;
            if (guard == 15) timer = 0; // durations far below one step: don't spin
        }
        b.acTimer = timer;
        if (down != b.acDown) {
            b.acDown = down;
            b.acInject = true;
            gl->handleButton(down, 1, true);
            b.acInject = false;
        }
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& b = Bot::get();
        if (!inPlay(this) || m_player1->m_isDead) {
            return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        }

        // Checkpoint removal detection: the count drops -> respawn at the checkpoint we fall
        // back to; resetLevel (PlayLayer hook) truncates the macro to the real resume frame.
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

        // Continue: the macro has finished playing -> keep going as a fresh recording
        if (b.mode == Mode::Replay && b.continueAfter && b.stepFrame >= b.macro.endFrame()) {
            b.continueAfter = false;
            b.macro.truncate(b.stepFrame);
            b.cursor = b.macro.inputs.size();
            b.sinceSave = 0;
            b.mode = Mode::Record;
            gdbot::note("GDBot: macro finished - recording continues", NotificationIcon::Success);
        }

        if (b.acOn || b.acDown) this->stepAutoclicker();

        if (b.mode == Mode::Replay) {
            auto& in = b.macro.inputs;
            while (b.cursor < in.size() && in[b.cursor].frame <= b.stepFrame) {
                auto const& i = in[b.cursor++];
                if (i.frame < b.stepFrame) b.lateInputs++;
                b.injecting = true;
                static_cast<GJBaseGameLayer*>(this)->handleButton(i.down, i.button, i.p1);
                b.injecting = false;
            }

            // The last input has been played: hand control to the player for good. Switching the
            // mode off means later deaths / checkpoint respawns just play normally instead of
            // restarting the macro (Continue has its own switch to recording at the macro's end).
            if (!in.empty() && b.cursor >= in.size() && !b.continueAfter) {
                b.mode = Mode::Off;
                b.injecting = false;
                Loader::get()->queueInMainThread([] {
                    gdbot::note("GDBot: macro finished - you have control", NotificationIcon::Success);
                });
            }
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (b.mode == Mode::Record) {
            auto& m = b.macro;
            auto& fr = m.frames;
            if (fr.empty()) m.startFrame = b.stepFrame;
            if (b.stepFrame >= m.startFrame && (b.stepFrame - m.startFrame) % m.stride == 0) {
                size_t idx = (b.stepFrame - m.startFrame) / m.stride;
                if (fr.size() > idx) fr.resize(idx);
                gdbot::FrameRec rec;
                rec.p1 = capturePlayer(m_player1);
                rec.p2 = capturePlayer(m_player2);
                if (!fr.empty()) {
                    rec.p1.xVel = (rec.p1.x - fr.back().p1.x) / m.stride; // per-step X displacement
                    rec.p2.xVel = (rec.p2.x - fr.back().p2.x) / m.stride;
                }
                while (fr.size() < idx) fr.push_back(rec); // never leave a hole
                fr.push_back(rec);
            }
            uint32_t every = std::max<uint32_t>(2400, (uint32_t)(m.tps * 10.f));
            if (b.autosave && ++b.sinceSave >= every) {
                b.sinceSave = 0;
                b.save();
            }
        }
        else if (b.mode == Mode::Replay && b.correction && b.macro.hasSample(b.stepFrame)) {
            auto const& t = b.macro.frames[(b.stepFrame - b.macro.startFrame) / b.macro.stride];
            if (correctPlayer(m_player1, t.p1, b.tolerance)) b.corrections++;
            if (m_gameState.m_isDualMode && correctPlayer(m_player2, t.p2, b.tolerance)) b.corrections++;
        }

        b.inStep = false;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto& b = Bot::get();
        if (!inPlay(this)) {
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }
        uint32_t frame = b.inStep ? b.stepFrame : (uint32_t)m_gameState.m_currentProgress;

        // Autoclicker takes over the primary button: remember what the player holds, and let
        // the clicker generate the real presses/releases.
        if (b.acOn && b.mode != Mode::Replay && !b.acInject && button == 1 && isPlayer1) {
            b.userHeld = down;
            return;
        }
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

    // TPS bypass: re-implementation of the step-size logic with a custom tick length.
    // EXPERIMENTAL -- see notes in the reply. TPS 240 keeps the vanilla behaviour.
    float getModifiedDelta(float dt) {
        auto& b = Bot::get();
        float tps = b.effectiveTps();
        if (tps == 240.f || !inPlay(this)) return GJBaseGameLayer::getModifiedDelta(dt);

        float modifier = std::min(1.f, (float)m_gameState.m_timeWarp);
        double step = (1.0 / (double)tps) * (double)modifier;
        double total = (double)dt + (double)m_extraDelta;
        double ticks = std::floor(total / step);
        m_extraDelta = static_cast<decltype(m_extraDelta)>(total - ticks * step);
        return (float)(ticks * step);
    }
};

// ---------------------------------------------------------------------------------------
// Level lifecycle, respawn truncation, noclip, tiny status text
// ---------------------------------------------------------------------------------------
class $modify(BotPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* mini = nullptr;
    };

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
        b.acDown = false; b.acTimer = 0; b.userHeld = false;
        if (b.mode == Mode::Off) return;
        uint32_t resume = (uint32_t)m_gameState.m_currentProgress;

        if (b.mode == Mode::Record) {
            b.macro.truncate(resume);
            if (b.autosave && !b.macro.frames.empty()) b.save(); // autosave on every respawn
        }
        else if (b.mode == Mode::Replay && b.verifyStart) {
            b.verifyStart = false;
            if (resume != b.macro.startFrame) {
                gdbot::note(fmt::format(
                    "GDBot: macro starts at frame {} but you respawned at {}. Restart from the same checkpoint/start.",
                    b.macro.startFrame, resume), NotificationIcon::Warning);
                b.mode = Mode::Off;
                b.continueAfter = false;
            }
        }
        b.cursor = b.macro.firstInputAt(resume);
        b.stepFrame = resume;
        b.lastCpCount = m_checkpointArray ? (int)m_checkpointArray->count() : 0;
    }

    // Noclip: ignore every death except the anti-cheat spike.
    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        if (Bot::get().noclipNow() && obj != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, obj);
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
// Pause menu: "Bot" button in the bottom-left corner opens the popup
// ---------------------------------------------------------------------------------------
class $modify(BotPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (!PlayLayer::get()) return; // e.g. editor playtest pause

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setZOrder(50);
        auto spr = ButtonSprite::create("Bot", 56, true, "bigFont.fnt", "GJ_button_02.png", 28.f, 0.6f);
        auto item = CCMenuItemExt::createSpriteExtra(spr, [](CCMenuItemSpriteExtra*) {
            if (auto p = BotPopup::create()) p->show();
        });
        item->setPosition({44.f, 28.f});
        menu->addChild(item);
        this->addChild(menu);
    }
};

// ---------------------------------------------------------------------------------------
// Speedhack (cached value; 1.0 = untouched)
// ---------------------------------------------------------------------------------------
class $modify(BotScheduler, CCScheduler) {
    void update(float dt) {
        static int tick = 0;
        if (++tick >= 30) { // pick up changes made in the settings page
            tick = 0;
            gdbot::g_speedVal = gdbot::clampSpeed(Mod::get()->getSettingValue<double>("speedhack"));
            gdbot::applySpeed();
        }
        float s = gdbot::g_speed;
        if (s == 1.f) return CCScheduler::update(dt);
        CCScheduler::update(dt * s);
    }
};
