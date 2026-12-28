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
#include <Geode/modify/PlayerObject.hpp>

#include <chrono>

#include "bot.hpp"
#include "popup.hpp"
#include "counter.hpp"
#include "marks.hpp"
#include "trajectory.hpp"

using gdbot::Bot;
using gdbot::Mode;
namespace count = gdbot::count;
namespace marks = gdbot::marks;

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
// what the game really ran, for the TPS / FPS readout
static int g_tickCount = 0;
static int g_frameCount = 0;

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
            b.acTimer = b.acRelMs; // next activation presses right away
            return;
        }

        // Every phase lasts at least one physics step, so this works at any TPS (at 240 TPS a
        // step is ~4.17 ms: 1 ms down / 1 ms up becomes one step down, one step up).
        double stepMs = 1000.0 / std::max(1.f, b.effectiveTps());
        b.acTimer += stepMs;
        double dur = b.acDown ? b.acHoldMs : b.acRelMs;
        if (b.acTimer + 1e-9 >= dur) {
            b.acTimer = (dur <= stepMs) ? 0.0 : b.acTimer - dur;
            b.acDown = !b.acDown;
            b.acInject = true;
            gl->handleButton(b.acDown, 1, true);
            b.acInject = false;
        }
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (!isHalfTick && inPlay(this)) ++g_tickCount;
        auto& b = Bot::get();
        if (!inPlay(this) || m_player1->m_isDead) {
            return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        }

        if (count::active()) { // the counter drives the inputs; no correction, autoclicker or recording
            if (!isHalfTick) count::onTick(this);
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
        b.halfTick = isHalfTick;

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
            while (b.cursor < in.size()) {
                auto const& i = in[b.cursor];
                // Click On Steps: an input recorded in the second half of a step is applied on the
                // half tick (or at the latest on the last tick of that step)
                bool due = i.frame < b.stepFrame
                    || (i.frame == b.stepFrame && (!b.clickSteps || !i.half || isHalfTick || isLastTick));
                if (!due) break;
                b.cursor++;
                if (i.frame < b.stepFrame) b.lateInputs++;
                b.injecting = true;
                static_cast<GJBaseGameLayer*>(this)->handleButton(i.down, i.button, i.p1);
                b.injecting = false;
                marks::onInput(PlayLayer::get(), i.frame, i.down, i.p1);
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

        if (b.mode == Mode::Replay) marks::trail(PlayLayer::get());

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
        else if (b.mode == Mode::Replay && b.correction && !(b.macro.flags & gdbot::kFlagEdited)
                 && b.macro.hasSample(b.stepFrame)) {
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
        if (count::active()) {
            if (count::s.own) GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return; // real input is blocked while counting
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
            i.half = (b.clickSteps && b.inStep && b.halfTick) ? 1 : 0;
            b.macro.inputs.push_back(i);
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // ---- TPS bypass ---------------------------------------------------------------------------------
    // Method from peony's write-up "60tps in 2.2 is a lie" (the one Silicate uses). Hooking only
    // getModifiedDelta does not work. What works:
    //   1. run ONE real update() per physics tick, each fed exactly 1/TPS (runTicks), and
    //   2. make getModifiedDelta agree: call the original (it keeps the game's bookkeeping), then
    //      return physicsDt * min(timeWarp, 1).
    // That is correct for any TPS above 240 (time warp included). Below 240 the game's own step
    // counter would also have to be patched, which is not done here, so those values are ignored.
    bool bypassNow() {
        return m_player1 && !m_player1->m_isDead && Bot::get().effectiveTps() > 240.f;
    }

    void runTicks(float dt) {
        auto& b = Bot::get();
        double physDt = 1.0 / (double)b.effectiveTps();
        b.tpsAcc += (double)dt; // dt already includes the speedhack
        int64_t steps = (int64_t)(b.tpsAcc / physDt);
        b.tpsAcc -= (double)steps * physDt;

        auto t0 = std::chrono::steady_clock::now();
        for (int64_t i = 0; i < steps; i++) {
            GJBaseGameLayer::update((float)physDt);
            if ((i & 7) == 7) {
                // never let one display frame take forever: drop the backlog and run slower than real time
                double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                if (ms > 50.0) { b.tpsAcc = 0; break; }
            }
        }
    }

    // Frame stepper. While it is on the whole game update is skipped (frozen). Each ">" press
    // runs the real update once with exactly one tick of time; "<" restores a stored snapshot.
    void update(float dt) {
        auto& b = Bot::get();
        if (!inPlay(this)) return GJBaseGameLayer::update(dt);
        ++g_frameCount;
        bool bypass = bypassNow();

        if (count::active()) {
            auto pl = PlayLayer::get();
            double physDt = 1.0 / (double)b.effectiveTps();
            double tick = physDt * (double)std::min(1.f, (float)m_gameState.m_timeWarp);
            count::drive(pl, [&] {
                m_extraDelta = static_cast<decltype(m_extraDelta)>(0);
                GJBaseGameLayer::update(bypass ? (float)physDt : (float)(tick * 1.002));
            });
            m_extraDelta = static_cast<decltype(m_extraDelta)>(0);
            return;
        }

        if (!b.stepper) {
            if (!bypass) { b.tpsAcc = 0; return GJBaseGameLayer::update(dt); }
            return runTicks(dt);
        }

        static bool logged = false;
        if (!logged) { logged = true; log::info("GDBot: frame stepper is controlling update()"); }

        if (b.stepReq <= 0) return; // frozen

        int n = std::min(b.stepReq, 2000);
        b.stepReq = 0;
        double physDt = 1.0 / (double)std::max(1.f, b.effectiveTps());
        double tick = physDt * (double)std::min(1.f, (float)m_gameState.m_timeWarp);
        auto pl = PlayLayer::get();
        for (int k = 0; k < n; k++) {
            if (m_player1->m_isDead) break;
            if (pl) {
                if (auto cp = pl->createCheckpoint()) { // state BEFORE this tick, so "<" can restore it
                    b.snaps.push_back({cp, (uint32_t)m_gameState.m_currentProgress});
                    if (b.snaps.size() > 240) b.snaps.pop_front();
                }
            }
            m_extraDelta = static_cast<decltype(m_extraDelta)>(0);
            // with the TPS bypass: exactly one physics tick; otherwise a hair more than one tick so
            // float rounding can never produce zero ticks
            GJBaseGameLayer::update(bypass ? (float)physDt : (float)(tick * 1.002));
        }
        m_extraDelta = static_cast<decltype(m_extraDelta)>(0);
    }

    float getModifiedDelta(float dt) {
        float original = GJBaseGameLayer::getModifiedDelta(dt); // always call it: it updates internal state
        if (!inPlay(this) || !bypassNow()) return original;
        double physDt = 1.0 / (double)Bot::get().effectiveTps();
        return (float)(physDt * (double)std::min(1.f, (float)m_gameState.m_timeWarp));
    }
};

// ---------------------------------------------------------------------------------------
// Level lifecycle, respawn truncation, noclip, tiny status text
// ---------------------------------------------------------------------------------------
class $modify(BotPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* mini = nullptr;
        CCMenu* stepMenu = nullptr;
        std::chrono::steady_clock::time_point rateStart = std::chrono::steady_clock::now();
        std::string rates;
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

        // frame stepper buttons (bottom centre, only visible while the stepper is on)
        auto sm = CCMenu::create();
        sm->setPosition({0, 0});
        sm->setZOrder(1001);
        sm->setVisible(false);
        auto mkStep = [&](char const* t, float x, std::function<void()> fn) {
            auto holder = CCNode::create();
            holder->setContentSize({52.f, 32.f});
            auto bg = ui::RRect::create({52.f, 32.f}, 14.f, ccColor3B{24, 30, 24}, 0.9f, ccColor3B{150, 170, 140}, 0.9f);
            bg->setPosition({26.f, 16.f});
            holder->addChild(bg);
            ui::label(holder, t, "bigFont.fnt", 0.55f, {26.f, 16.f}, {0.5f, 0.5f}, ccColor3B{240, 245, 235});
            auto item = CCMenuItemExt::createSpriteExtra(holder, [fn](CCMenuItemSpriteExtra*) { fn(); });
            item->setPosition({x, 30.f});
            sm->addChild(item);
        };
        mkStep("<<", win.width / 2 - 88.f, [] { gdbot::act::stepBack(Bot::get().stepSize); });
        mkStep("<", win.width / 2 - 30.f, [] { gdbot::act::stepBack(1); });
        mkStep(">", win.width / 2 + 30.f, [] { Bot::get().stepReq += 1; });
        mkStep(">>", win.width / 2 + 88.f, [] { Bot::get().stepReq += Bot::get().stepSize; });
        m_fields->stepMenu = sm;
        this->addChild(sm);

        this->schedule(schedule_selector(BotPlayLayer::updateMini), 0.1f);
    }

    void updateMini(float) {
        auto& b = Bot::get();
        if (m_fields->stepMenu) {
            m_fields->stepMenu->setVisible(b.stepper);
            m_fields->stepMenu->setEnabled(b.stepper);
        }
        std::string s;
        if (count::active()) {
            auto const& c = count::s;
            s = fmt::format("COUNTING input {}/{}  offset {}  (pause to stop)", c.index + 1, c.last,
                c.side < 0 ? 0 : (c.side == 0 ? -c.offset : c.offset));
        }
        else if (b.stepper) s = fmt::format("STEP  frame {}", (uint32_t)m_gameState.m_currentProgress);
        else if (b.showStatus && b.mode != Mode::Off) {
            s = fmt::format("{} {}", b.mode == Mode::Record ? "REC" : "PLAY", (uint32_t)m_gameState.m_currentProgress);
        }
        auto now = std::chrono::steady_clock::now();
        double secs = std::chrono::duration<double>(now - m_fields->rateStart).count();
        if (secs >= 0.5) {
            m_fields->rates = fmt::format("real {:.0f} TPS  {:.0f} FPS", g_tickCount / secs, g_frameCount / secs);
            g_tickCount = g_frameCount = 0;
            m_fields->rateStart = now;
        }
        if ((b.tpsOn || b.fpsOn) && !count::active()) s += (s.empty() ? "" : "  ") + m_fields->rates;
        m_fields->mini->setString(s.c_str());
    }

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        count::abort();
        count::rows.clear();
        marks::clear();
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
        b.snaps.clear();
        marks::clear();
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
        if (b.mode == Mode::Replay && !count::active()) marks::build(this);
        b.cursor = b.macro.firstInputAt(resume);
        b.stepFrame = resume;
        b.lastCpCount = m_checkpointArray ? (int)m_checkpointArray->count() : 0;
    }

    // Noclip: ignore every death except the anti-cheat spike.
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayLayer::destroyPlayer", Priority::VeryEarly);
    }

    void storeCheckpoint(CheckpointObject* cp) {
        if (!count::active()) PlayLayer::storeCheckpoint(cp); // keep the respawn point fixed
    }

    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        if (traj::simulating) { // only the hidden trajectory copy can be dying here
            if (obj != m_anticheatSpike) traj::dead = true;
            return;
        }
        if (count::active() && obj != m_anticheatSpike) { count::s.dead = true; return; }
        if (Bot::get().noclipNow() && obj != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, obj);
    }

    // The end wall only STARTS an animation; the end screen appears later, after counting has
    // moved on. So a trial that reaches the end must be stopped here, before it is scheduled.
    void playEndAnimationToPos(CCPoint position) {
        if (traj::simulating) { traj::halted = true; return; }
        if (count::active()) { count::s.complete = true; return; }
        PlayLayer::playEndAnimationToPos(position);
    }

    void playPlatformerEndAnimationToPos(CCPoint position, bool instant) {
        if (count::active()) { count::s.complete = true; return; }
        PlayLayer::playPlatformerEndAnimationToPos(position, instant);
    }

    void showCompleteEffect() {
        if (!count::active()) PlayLayer::showCompleteEffect();
    }

    void showCompleteText() {
        if (!count::active()) PlayLayer::showCompleteText();
    }

    void showEndLayer() {
        if (!count::active()) PlayLayer::showEndLayer();
    }

    void levelComplete() {
        if (count::active()) { count::s.complete = true; return; }
        PlayLayer::levelComplete();
        Bot::get().finish();
    }

    void onQuit() {
        count::abort();
        marks::clear();
        Bot::get().finish();
        Bot::get().mode = Mode::Off;
        PlayLayer::onQuit();
    }
};

// ---------------------------------------------------------------------------------------
// Frame counter: place an input partway through a tick (approach from Click Between Frames)
// ---------------------------------------------------------------------------------------
class $modify(BotPlayer, PlayerObject) {
    void clearStepCollisions() {
        m_collisionLogTop->removeAllObjects();
        m_collisionLogBottom->removeAllObjects();
        m_collisionLogLeft->removeAllObjects();
        m_collisionLogRight->removeAllObjects();
        m_lastCollisionTop = m_lastCollisionBottom = -1;
        m_lastCollisionLeft = m_lastCollisionRight = -1;
    }

    void update(float dt) {
        auto pl = PlayLayer::get();
        if (!count::active() || !pl || !count::pendingFor(pl, this)) return PlayerObject::update(dt);

        auto& c = count::s;
        float done = 0.f;
        while (count::pendingFor(pl, this)) {
            auto in = c.run[c.next++];
            float frac = count::fracOf(in);
            bool canAct = m_isOnGround || m_isDashing || m_isDart || m_isBird || m_isShip || m_isSwing
                || (m_isRobot && !in.down) || (in.down && m_touchingRings->count() > 0);
            if (canAct && frac > done) {
                bool onGround = m_isOnGround;
                float part = dt * (frac - done);
                PlayerObject::update(part);
                if (done == 0.f && ((m_yVelocity < 0) ^ m_isUpsideDown)) m_isOnGround = onGround;
                pl->checkCollisions(this, (m_isOnSlope && !m_isDart) ? dt : 0.f, true);
                PlayerObject::updateRotation(part);
                this->clearStepCollisions();
                done = frac;
            }
            count::send(pl, in.down, in.button, in.p1);
        }
        PlayerObject::update(dt * (1.f - done));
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
            Bot::get().syncFps(); // frame rate follows a running TPS bypass, restored when it stops
        }
        float s = gdbot::g_speed;
        if (s == 1.f) return CCScheduler::update(dt);
        CCScheduler::update(dt * s);
    }
};
