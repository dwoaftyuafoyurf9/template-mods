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
            }

            // The last input has been played: hand control to the player for good. Switching the
            // mode off means later deaths / checkpoint respawns just play normally instead of
            // restarting the macro (Continue has its own switch to recording at the macro's end).
            if (!in.empty() && b.cursor >= in.size() && !b.continueAfter && !b.win.active) {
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
        else if (b.mode == Mode::Replay && (b.correction || b.win.active)
                 && (!b.win.trial || b.stepFrame < b.win.corrUntil) && !(b.macro.flags & gdbot::kFlagEdited)
                 && b.macro.hasSample(b.stepFrame)) {
            auto const& t = b.macro.frames[(b.stepFrame - b.macro.startFrame) / b.macro.stride];
            if (correctPlayer(m_player1, t.p1, b.tolerance)) b.corrections++;
            if (m_gameState.m_isDualMode && correctPlayer(m_player2, t.p2, b.tolerance)) b.corrections++;
        }

        // Frame Window Counter: remember where the player was when each tested input happened
        if (b.win.active && !b.win.trial) {
            while (!b.win.awaiting.empty()) {
                auto& wr = b.win.res[b.win.awaiting.front()];
                if (wr.frame > b.stepFrame) break;
                wr.x = m_player1->getPositionX();
                wr.y = m_player1->getPositionY();
                wr.posSet = true;
                b.win.awaiting.pop_front();
            }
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
            i.half = (b.clickSteps && b.inStep && b.halfTick) ? 1 : 0;
            b.macro.inputs.push_back(i);
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // =========================================================================================
    // Frame Window Counter
    // The bot replays the macro with the game under its control. Shortly before every click or
    // release it stores a snapshot, then tests that input shifted by +1, +2 ... and -1, -2 ...
    // frames (restoring the snapshot each time) until the player dies. window = fwd + back + 1.
    // =========================================================================================
    void tickOnce() {
        auto& b = Bot::get();
        double tick = (1.0 / (double)std::max(1.f, b.effectiveTps()))
                    * (double)std::min(1.f, (float)m_gameState.m_timeWarp);
        m_extraDelta = static_cast<decltype(m_extraDelta)>(0);
        GJBaseGameLayer::update((float)(tick * 1.002)); // a hair over one tick -> exactly one tick
        m_extraDelta = static_cast<decltype(m_extraDelta)>(0);
    }

    void restoreSnap() {
        auto& w = Bot::get().win;
        auto pl = PlayLayer::get();
        if (!pl || !w.snap.data()) return;
        pl->loadFromCheckpoint(w.snap.data());
        pl->m_gameState.m_currentProgress = (decltype(pl->m_gameState.m_currentProgress))w.snapFrame;
    }

    // restores the snapshot and arms a trial with the current input moved by `shift` frames;
    // returns false when that shift is impossible (it would land before the snapshot / its press)
    bool startTrial(int shift) {
        auto& b = Bot::get();
        auto& w = b.win;
        size_t ci = w.clicks[w.cur];
        auto const& in = w.saved[ci];
        int64_t nf = (int64_t)in.frame + shift;
        if (nf < (int64_t)w.snapFrame) return false;

        w.trialIn = w.saved;
        w.trialIn[ci].frame = (uint32_t)nf;
        int64_t inputEnd = nf; // last frame of the tested input (its release, for a press)
        if (in.down) {
            // a press: its release follows by `frac` of the shift (alignment); frac 1 keeps the hold length
            for (size_t j = ci + 1; j < w.saved.size(); j++) {
                auto const& r = w.saved[j];
                if (!r.down && r.button == in.button && r.p1 == in.p1) {
                    int64_t nr = (int64_t)r.frame + (int64_t)std::llround((double)shift * w.frac);
                    w.trialIn[j].frame = (uint32_t)std::max<int64_t>(nr, nf + 1);
                    inputEnd = std::max<int64_t>(nr, nf + 1);
                    break;
                }
            }
        }
        else {
            // a release can't be moved before its own press
            for (size_t j = ci; j-- > 0;) {
                auto const& p = w.saved[j];
                if (p.down && p.button == in.button && p.p1 == in.p1) {
                    if (nf <= (int64_t)p.frame) return false;
                    break;
                }
            }
        }
        std::stable_sort(w.trialIn.begin(), w.trialIn.end(), [](gdbot::Input const& a, gdbot::Input const& c) {
            return a.frame != c.frame ? a.frame < c.frame : a.half < c.half;
        });
        b.macro.inputs = w.trialIn;
        restoreSnap();
        b.cursor = b.macro.firstInputAt(w.snapFrame);
        w.trial = true;
        w.trials++;
        // stay on the recorded path only until the EARLIER of the original and the moved input.
        // Past the original input the recording itself would jump for us and hide a late click.
        w.corrUntil = (uint32_t)std::min<int64_t>(nf, (int64_t)in.frame);
        w.died = false;
        w.guard = 0;
        w.deathFrame = 0;
        double T = std::max(1.f, b.effectiveTps());
        w.horizon = std::min(w.baseHorizon + (uint32_t)std::max(0, shift), w.limit);
        // frames while the input is still going on prove nothing: only judge after it has finished
        w.horizon = std::max(w.horizon, (uint32_t)inputEnd + (uint32_t)(0.15 * T));
        w.hardCap = w.horizon + (uint32_t)(0.6 * T);
        return true;
    }

    void finishClick() {
        auto& b = Bot::get();
        auto& w = b.win;
        auto& r = w.res.back();
        r.fwd = w.bestFwd;
        r.back = w.bestBack;
        r.capped = w.bestCapped;
        b.macro.inputs = w.saved; // back to the real inputs
        restoreSnap();
        b.cursor = b.macro.firstInputAt(w.snapFrame);
        w.trial = false;
        w.cur++;
    }

    void beginAlignment() {
        auto& w = Bot::get().win;
        w.frac = w.alignCount <= 1 ? 1.0 : (double)w.align / (double)(w.alignCount - 1);
        w.dir = 1; w.shift = 1; w.fwdOk = 0; w.backOk = 0;
        w.fwdCapped = false; w.backCapped = false;
        if (!startTrial(w.shift)) finishClick();
    }

    // the original macro dies around this input, so it can't be measured: drop it
    void abandonClick() {
        auto& b = Bot::get();
        auto& w = b.win;
        w.res.pop_back();
        if (!w.awaiting.empty() && w.awaiting.back() == w.res.size()) w.awaiting.pop_back();
        w.skipped++;
        b.macro.inputs = w.saved;
        restoreSnap();
        b.cursor = b.macro.firstInputAt(w.snapFrame);
        w.trial = false;
        w.cur++;
    }

    void onTrialResult(bool ok) {
        auto& w = Bot::get().win;

        if (w.baseline) {
            // result of the UNSHIFTED input: if it already dies, only judge trials up to that point
            w.baseline = false;
            if (!ok) { abandonClick(); return; } // the original input already dies -> can't be measured
            beginAlignment();
            return;
        }

        bool done = false;
        if (w.dir > 0) {
            if (ok) {
                w.fwdOk = w.shift;
                if (w.shift >= w.cap) { w.fwdCapped = true; w.dir = -1; w.shift = -1; }
                else w.shift++;
            }
            else { w.dir = -1; w.shift = -1; }
        }
        else {
            if (ok) {
                w.backOk = -w.shift;
                if (-w.shift >= w.cap) { w.backCapped = true; done = true; }
                else w.shift--;
            }
            else done = true;
        }

        if (!done && !startTrial(w.shift)) {
            // that shift is impossible: treat as the limit of this direction
            if (w.dir > 0) { w.dir = -1; w.shift = -1; if (!startTrial(w.shift)) done = true; }
            else done = true;
        }
        if (!done) return;

        // one alignment finished: keep the best (highest) window
        int total = w.fwdOk + w.backOk + 1;
        if (total > w.bestTotal) {
            w.bestTotal = total; w.bestFwd = w.fwdOk; w.bestBack = w.backOk;
            w.bestCapped = w.fwdCapped || w.backCapped;
        }
        if (w.align + 1 < w.alignCount) { w.align++; beginAlignment(); }
        else finishClick();
    }

    // one unit of work: 0 = keep going, 1 = this frame's normal update ran (yield), 2 = finished
    int windowStep(float dt) {
        auto& b = Bot::get();
        auto& w = b.win;
        auto pl = PlayLayer::get();
        if (!pl) return 2;
        uint32_t progress = (uint32_t)m_gameState.m_currentProgress;

        if (w.trial) {
            if (!w.died && (m_player1->m_isDead || (m_gameState.m_isDualMode && m_player2 && m_player2->m_isDead))) {
                w.died = true; // some deaths set the flag without going through destroyPlayer
                w.deaths++;
                w.deathFrame = progress;
            }
            if (w.died) { onTrialResult(false); return 0; }
            if (progress >= w.horizon) {
                bool air = false;
                if (w.cube) {
                    auto const& tin = w.saved[w.clicks[w.cur]];
                    PlayerObject* tp = tin.p1 ? m_player1 : m_player2;
                    air = tp && !tp->m_isOnGround;
                }
                if (!(air && progress < w.hardCap)) { onTrialResult(true); return 0; }
            }
            // the frame counter must move while we tick, otherwise the game isn't running
            if (progress == w.lastProgress) {
                if (++w.stall > 400) { w.stuck = true; return 2; }
            }
            else { w.stall = 0; w.lastProgress = progress; }
            if (++w.guard > 20000) { onTrialResult(false); return 0; } // safety net
            tickOnce();
            return 0;
        }

        if (w.cur >= w.clicks.size()) return 2;
        size_t ci = w.clicks[w.cur];
        auto const& in = w.saved[ci];
        // a few frames of margin: the normal pass moves several ticks per display frame
        uint32_t f0 = (uint32_t)std::max<int64_t>((int64_t)b.macro.startFrame, (int64_t)in.frame - w.cap - 6);

        if (progress < f0) {
            // PASS: the game plays the macro through its normal update, exactly like a normal replay
            if (progress == w.lastProgress) {
                if (++w.stall > 600) { w.stuck = true; return 2; }
            }
            else { w.stall = 0; w.lastProgress = progress; }
            GJBaseGameLayer::update(dt);
            return 1;
        }
        w.stall = 0;
        w.lastProgress = progress;

        // is the player a cube here? releases do nothing for a cube, so they are skipped
        PlayerObject* pp = in.p1 ? m_player1 : m_player2;
        bool cube = pp && !(pp->m_isShip || pp->m_isBird || pp->m_isBall || pp->m_isDart
                            || pp->m_isRobot || pp->m_isSpider || pp->m_isSwing);
        if (!in.down && cube) { w.cur++; return 0; }

        auto cp = pl->createCheckpoint();
        if (!cp) { w.stuck = true; return 2; }
        w.snap = cp;
        w.snapFrame = progress;
        w.cube = cube;

        gdbot::WinResult r;
        r.frame = in.frame;
        r.release = !in.down;
        w.res.push_back(r);
        w.awaiting.push_back(w.res.size() - 1);

        // how long each simulation runs: until shortly after the next press
        bool found = false;
        uint32_t nextPress = 0;
        for (size_t k = ci + 1; k < w.saved.size(); k++) {
            if (w.saved[k].down && w.saved[k].button == 1 && w.saved[k].frame > in.frame) {
                nextPress = w.saved[k].frame; found = true; break;
            }
        }
        double T = std::max(1.f, b.effectiveTps());
        uint32_t minAfter = (uint32_t)(0.5 * T);   // a normal jump lasts about this long
        uint32_t maxAfter = (uint32_t)(1.4 * T);
        uint32_t margin = (uint32_t)(0.25 * T);
        uint32_t endAt = found ? std::max(nextPress + margin, in.frame + minAfter) : in.frame + maxAfter;
        w.baseHorizon = std::min(endAt, in.frame + maxAfter);

        // Search Depth: several alignments of the paired release; releases and cube presses need only one
        int depth = w.depthOn ? w.depth : 1;
        w.alignCount = (in.down && !cube) ? std::max(1, depth) : 1;
        w.align = 0;
        w.bestTotal = 0; w.bestFwd = 0; w.bestBack = 0; w.bestCapped = false;
        w.lastProgress = progress; w.stall = 0;

        // first run the unshifted input: it tells us where the original macro itself would die
        w.baseline = true;
        w.limit = 0xFFFFFFFFu;
        if (!startTrial(0)) { w.baseline = false; beginAlignment(); }
        return 0;
    }

    void finishCount() {
        auto& b = Bot::get();
        auto& w = b.win;
        b.macro.inputs = w.saved;
        w.active = false;
        w.trial = false;
        w.snap = Ref<CheckpointObject>();
        b.mode = Mode::Off;
        w.dirty = true; // build markers + counter
        bool stuck = w.stuck;
        w.stuck = false;
        size_t n = w.res.size();
        int skipped = w.skipped, deaths = w.deaths, trials = w.trials;
        Loader::get()->queueInMainThread([n, stuck, skipped, deaths, trials] {
            if (stuck) {
                gdbot::note("GDBot: counting stopped - the game stopped advancing", NotificationIcon::Error);
                return;
            }
            gdbot::note(fmt::format("GDBot: counted {} inputs, skipped {}. Deaths seen: {} in {} trials",
                n, skipped, deaths, trials), skipped ? NotificationIcon::Warning : NotificationIcon::Success);
            if (trials > 0 && deaths == 0) {
                gdbot::note("GDBot: no deaths were detected at all - the windows are NOT reliable", NotificationIcon::Error);
            }
            gdbot::act::replay(); // only after a count: play the macro so each window shows up as it happens
        });
    }

    void windowUpdate(float dt) {
        auto& b = Bot::get();
        auto& w = b.win;
        auto pl = PlayLayer::get();

        if (w.requested && !w.active) {
            w.requested = false;
            if (b.mode != Mode::Replay || !pl) { // the respawn did not land on the macro's first frame
                if (b.mode == Mode::Replay) b.mode = Mode::Off;
                return;
            }
            w.saved = b.macro.inputs;
            w.clicks.clear();
            for (size_t i = 0; i < w.saved.size(); i++) {
                if (w.saved[i].button == 1) w.clicks.push_back(i); // clicks and releases
            }
            w.res.clear();
            w.awaiting.clear();
            w.cur = 0;
            w.trial = false;
            w.stall = 0;
            w.stuck = false;
            w.skipped = 0;
            w.deaths = 0;
            w.trials = 0;
            w.baseline = false;
            w.lastProgress = (uint32_t)m_gameState.m_currentProgress;
            w.active = true;
            b.cursor = b.macro.firstInputAt((uint32_t)m_gameState.m_currentProgress);
            gdbot::note("GDBot: counting frame windows...");
        }
        if (!w.active) return;

        auto t0 = std::chrono::steady_clock::now();
        for (;;) {
            int r = windowStep(dt);
            if (r == 2) { finishCount(); return; }
            if (r == 1) return; // a normal frame was played
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (ms > 10.0) {
                // out of time slice: still let the game draw a normal frame (dt = 0 changes nothing)
                break;
            }
        }
    }

    // Frame stepper. While it is on the whole game update is skipped (frozen). Each ">" press
    // runs the real update once with exactly one tick of time; "<" restores a stored snapshot.
    void update(float dt) {
        auto& b = Bot::get();
        if ((b.win.requested || b.win.active) && inPlay(this)) { windowUpdate(dt); return; }
        if (!b.stepper || !inPlay(this)) return GJBaseGameLayer::update(dt);

        static bool logged = false;
        if (!logged) { logged = true; log::info("GDBot: frame stepper is controlling update()"); }

        if (b.stepReq <= 0) return; // frozen

        int n = std::min(b.stepReq, 2000);
        b.stepReq = 0;
        double tick = (1.0 / (double)std::max(1.f, b.effectiveTps()))
                    * (double)std::min(1.f, (float)m_gameState.m_timeWarp);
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
            // a hair more than one tick so float rounding can never produce zero ticks
            GJBaseGameLayer::update((float)(tick * 1.002));
        }
        m_extraDelta = static_cast<decltype(m_extraDelta)>(0);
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
// ---- Frame Window Counter visuals -----------------------------------------------------------
static ccColor3B const kBucketCol[9] = {
    {255, 105, 235}, {176, 112, 255}, {112, 112, 255}, {92, 186, 255}, {104, 236, 104},
    {255, 255, 255}, {255, 242, 84}, {255, 172, 62}, {255, 84, 78},
};
static char const* const kBucketName[9] = {"17+:", "13+:", "9+:", "7-8:", "5-6:", "4:", "3:", "2:", "1:"};

static int bucketOf(int t) {
    return t >= 17 ? 0 : t >= 13 ? 1 : t >= 9 ? 2 : t >= 7 ? 3 : t >= 5 ? 4 : t == 4 ? 5 : t == 3 ? 6 : t == 2 ? 7 : 8;
}

// ring + number, coloured by window size (sized to sit nicely next to a 30-unit block)
static CCNode* makeWinMarker(gdbot::WinResult const& r) {
    auto col = kBucketCol[bucketOf(r.total())];
    auto node = CCNode::create();
    node->setPosition({r.x, r.y});

    auto d = CCDrawNode::create();
    auto ring = [&](float rad, float thick, ccColor4F c) {
        CCPoint prev = ccp(rad, 0.f);
        for (int i = 1; i <= 28; i++) {
            float a = 6.2831853f * i / 28.f;
            CCPoint cur = ccp(rad * std::cos(a), rad * std::sin(a));
            d->drawSegment(prev, cur, thick / 2.f, c);
            prev = cur;
        }
    };
    ring(10.5f, 8.f, ui::f4({0, 0, 0}));        // black outline
    ring(10.5f, 5.f, ui::f4(col));              // coloured ring
    d->drawDot(ccp(0.f, 0.f), 4.6f, ui::f4({0, 0, 0}, 0.55f));
    d->drawDot(ccp(0.f, 0.f), 3.4f, ui::f4(ui::mix(col, ccColor3B{255, 255, 255}, 0.55f), 0.8f));
    node->addChild(d);

    auto lbl = CCLabelBMFont::create(fmt::format("{}{}", r.total(), r.capped ? "+" : "").c_str(), "bigFont.fnt");
    lbl->setScale(0.3f);
    lbl->setAnchorPoint({1.f, 0.5f});
    lbl->setPosition({-16.f, 0.f});
    lbl->setColor(col);
    node->addChild(lbl);
    return node;
}

class $modify(BotPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* mini = nullptr;
        CCMenu* stepMenu = nullptr;
        // Frame Window Counter display
        std::vector<CCNode*> markers;
        CCNode* hud = nullptr;
        CCLabelBMFont* hudVals[9] = {};
        size_t shown = 0;
        size_t hudN = (size_t)-1;
    };

    // markers appear when their input's frame is reached; the counter adds them up as they appear
    void buildWinViz() {
        auto& w = Bot::get().win;
        w.dirty = false;
        for (auto n : m_fields->markers) n->removeFromParent();
        m_fields->markers.clear();
        if (m_fields->hud) { m_fields->hud->removeFromParent(); m_fields->hud = nullptr; }
        m_fields->shown = 0;
        m_fields->hudN = (size_t)-1;
        if (w.res.empty() || !m_objectLayer) return;

        for (auto const& r : w.res) {
            CCNode* node = r.posSet ? makeWinMarker(r) : CCNode::create();
            node->setVisible(false);
            m_objectLayer->addChild(node, 3000);
            m_fields->markers.push_back(node);
        }

        auto win = CCDirector::get()->getWinSize();
        auto hud = CCNode::create();
        hud->setVisible(w.showCounter);
        for (int i = 0; i < 9; i++) {
            float y = win.height - 17.f - i * 27.f;
            auto l = CCLabelBMFont::create(kBucketName[i], "bigFont.fnt");
            l->setScale(0.46f);
            l->setAnchorPoint({0, 0.5f});
            l->setPosition({6.f, y});
            l->setColor(kBucketCol[i]);
            hud->addChild(l);
            auto v = CCLabelBMFont::create("0", "bigFont.fnt");
            v->setScale(0.46f);
            v->setPosition({70.f, y});
            v->setColor(kBucketCol[i]);
            hud->addChild(v);
            m_fields->hudVals[i] = v;
        }
        this->addChild(hud, 1000);
        m_fields->hud = hud;
    }

    void updateWinViz(float) {
        auto& w = Bot::get().win;
        if (w.dirty) buildWinViz();
        if (w.res.empty() || w.active) return;

        uint32_t cur = (uint32_t)m_gameState.m_currentProgress;
        size_t n = std::upper_bound(w.res.begin(), w.res.end(), cur,
            [](uint32_t f, gdbot::WinResult const& r) { return f < r.frame; }) - w.res.begin();

        if (n != m_fields->shown) {
            size_t lo = std::min(n, m_fields->shown), hi = std::max(n, m_fields->shown);
            for (size_t i = lo; i < hi && i < m_fields->markers.size(); i++) {
                m_fields->markers[i]->setVisible(w.showMarkers && w.res[i].posSet && i < n);
            }
            m_fields->shown = n;
        }
        if (m_fields->hud) {
            m_fields->hud->setVisible(w.showCounter);
            if (n != m_fields->hudN) {
                int counts[9] = {};
                for (size_t i = 0; i < n; i++) counts[bucketOf(w.res[i].total())]++;
                for (int i = 0; i < 9; i++) m_fields->hudVals[i]->setString(std::to_string(counts[i]).c_str());
                m_fields->hudN = n;
            }
        }
    }

    void buildMini() {
        auto win = CCDirector::get()->getWinSize();
        auto l = CCLabelBMFont::create("", "chatFont.fnt");
        l->setScale(0.55f);
        l->setAnchorPoint({1.f, 0.5f});
        l->setPosition({win.width - 6.f, win.height - 12.f});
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
        this->schedule(schedule_selector(BotPlayLayer::updateWinViz)); // every frame
    }

    void updateMini(float) {
        auto& b = Bot::get();
        if (m_fields->stepMenu) {
            m_fields->stepMenu->setVisible(b.stepper);
            m_fields->stepMenu->setEnabled(b.stepper);
        }
        std::string s;
        if (b.win.active || b.win.requested) s = fmt::format("COUNT {}/{}", b.win.cur, b.win.clicks.size());
        else if (b.stepper) s = fmt::format("STEP  frame {}", (uint32_t)m_gameState.m_currentProgress);
        else if (b.showStatus && b.mode != Mode::Off) {
            s = fmt::format("{} {}", b.mode == Mode::Record ? "REC" : "PLAY", (uint32_t)m_gameState.m_currentProgress);
        }
        m_fields->mini->setString(s.c_str());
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
        b.snaps.clear();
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
        auto& bw = Bot::get().win;
        if (bw.active) { // counting: a death only ends the current trial, no death animation / respawn
            if (obj && obj == m_anticheatSpike) return; // GD's anti-cheat reacts to our snapshot restores; not a real death
            if (bw.trial && !bw.died) {
                bw.died = true;
                bw.deaths++;
                bw.deathFrame = (uint32_t)m_gameState.m_currentProgress;
            }
            return;
        }
        if (Bot::get().noclipNow() && obj != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, obj);
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        Bot::get().finish();
    }

    void onQuit() {
        gdbot::act::cancelCount();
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
