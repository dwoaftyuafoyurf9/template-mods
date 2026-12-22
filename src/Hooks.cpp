// Gameplay / visual hooks.
#include "Core.hpp"
#include "Theme.hpp"

#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCTransitionScene.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/ui/Notification.hpp>

#include <ctime>

using namespace geode::prelude;
using namespace code;

// ───────────────────────── speedhack + frame splitting ─────────────────────────
static float s_lastPitch = 1.f;
static int s_pitchTick = 0;

static void syncAudio(float speed) {
    bool want = on(T::SyncAudio);
    float target = want ? speed : 1.f;
    bool changed = std::abs(target - s_lastPitch) > 0.001f;
    // re-apply now and then: the music channel is recreated when a level (re)starts
    if (!changed && (++s_pitchTick % 20) != 0) return;
    if (!changed && !want) return;
    if (auto engine = FMODAudioEngine::sharedEngine()) {
        if (engine->m_globalChannel) engine->m_globalChannel->setPitch(std::clamp(target, 0.1f, 8.f));
    }
    s_lastPitch = target;
}

class $modify(CodeScheduler, CCScheduler) {
    void update(float dt) {
        if (dt > 0.f) g.fps = g.fps * 0.92 + (1.0 / dt) * 0.08;

        bool inLevel = PlayLayer::get() != nullptr;
        float speed = val(V::Speed);
        int split = splitCount();
        if (on(T::SpeedInLevel) && !inLevel) speed = 1.f;
        if (on(T::SplitInLevel) && !inLevel) split = 1;

        syncAudio(speed);

        float d = dt * speed;
        if (split <= 1) {
            CCScheduler::update(d);
            return;
        }
        // Frame splitting: run the frame as N equal sub-updates so physics, input and
        // collision are resolved at 1/N granularity instead of once per frame.
        float sub = d / (float)split;
        for (int i = 0; i < split; ++i) CCScheduler::update(sub);
    }
};

// ───────────────────────── menus ─────────────────────────
class $modify(CodeTransition, CCTransitionScene) {
    bool initWithDuration(float t, CCScene* scene) {
        return CCTransitionScene::initWithDuration(on(T::NoTransition) ? 0.001f : t, scene);
    }
};

class $modify(CodeGameManager, GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        if (on(T::UnlockIcons)) return true;
        return GameManager::isIconUnlocked(id, type);
    }
    bool isColorUnlocked(int id, UnlockType type) {
        if (on(T::UnlockColors)) return true;
        return GameManager::isColorUnlocked(id, type);
    }
};

// ───────────────────────── player ─────────────────────────
class $modify(CodePlayer, PlayerObject) {
    void playDeathEffect() {
        if (on(T::NoDeathFx)) return;
        PlayerObject::playDeathEffect();
    }
    void playSpawnEffect() {
        if (on(T::NoSpawnFx)) return;
        PlayerObject::playSpawnEffect();
    }
    void spawnCircle() {
        if (on(T::NoCircle)) return;
        PlayerObject::spawnCircle();
    }
    void toggleGhostEffect(GhostType type) {
        PlayerObject::toggleGhostEffect(on(T::NoGhost) ? GhostType::Disabled : type);
    }
    bool pushButton(PlayerButton button) {
        if (auto pl = PlayLayer::get()) {
            if (this == pl->m_player1 || this == pl->m_player2) {
                g.clicks.push_back(nowSeconds());
                if (g.clicks.size() > 512) g.clicks.pop_front();
            }
        }
        if (on(T::JumpHack)) this->m_isOnGround = true;
        return PlayerObject::pushButton(button);
    }
};

// ───────────────────────── triggers ─────────────────────────
class $modify(CodeBase, GJBaseGameLayer) {
    void applyTimeWarp(float warp) {
        if (on(T::IgnoreWarp)) return;
        GJBaseGameLayer::applyTimeWarp(warp);
    }
};

// ───────────────────────── play layer ─────────────────────────
namespace {

bool isHazard(GameObjectType t) { return t == GameObjectType::Hazard; }

bool shouldBlock(PlayLayer* pl, PlayerObject* p, GameObject* o) {
    bool b = on(T::Noclip);
    if (p == pl->m_player1 && on(T::NoclipP1)) b = true;
    if (p == pl->m_player2 && on(T::NoclipP2)) b = true;

    if (!o || o == pl->m_anticheatSpike) {
        if (on(T::NoBounds)) b = true;
    }
    else if (isHazard(o->m_objectType)) { if (on(T::NoSpikes)) b = true; }
    else if (o->m_objectType == GameObjectType::AnimatedHazard) { if (on(T::NoSaws)) b = true; }
    else if (o->m_objectType == GameObjectType::Solid) { if (on(T::NoSolids)) b = true; }
    else if (o->m_objectType == GameObjectType::Slope) { if (on(T::NoSlopes)) b = true; }

    if (!b) return false;
    if (on(T::NoclipPractice) && !pl->m_isPracticeMode) return false;
    float pct = pl->getCurrentPercent();
    if (pct < val(V::NoclipFrom) || pct > val(V::NoclipTo)) return false;
    return true;
}

// Hides a node while a hack wants it hidden and puts it back exactly as we found it.
struct Hider {
    CCNode* node = nullptr;
    bool applied = false;
    bool orig = true;
};

void hideNode(Hider& h, CCNode* n, bool want) {
    if (!n) { h = Hider{}; return; }
    if (h.node != n) h = Hider{};   // node was rebuilt by the game
    if (want) {
        if (!h.applied) { h.orig = n->isVisible(); h.applied = true; h.node = n; }
        n->setVisible(false);
    }
    else if (h.applied) {
        n->setVisible(h.orig);
        h = Hider{};
    }
}

std::string clockText() {
    std::time_t t = std::time(nullptr);
    std::tm* tm = std::localtime(&t);
    char buf[16] = {0};
    if (tm) std::strftime(buf, sizeof(buf), "%H:%M:%S", tm);
    return buf;
}

std::string hms(double s) {
    int total = (int)s;
    return fmt::format("{}:{:02}:{:02}", total / 3600, (total / 60) % 60, total % 60);
}

} // namespace

class $modify(CodePlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* hud = nullptr;
        std::string lastText;
        double lastHud = 0.0;
        float cpTimer = 0.f;
        bool forcedTest = false;
        bool prevDead = false;
        bool decApplied = false;
        bool origDec = false;
        Hider hid[28];
    };

    // ---- lifecycle ----
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g.noclipDeaths = 0;
        g.frames = 0;
        g.deadFrames = 0;
        g.clicks.clear();
        g.tainted = cheating();
        this->createHud();
        return true;
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        if (on(T::AutoPractice) && !m_isPracticeMode) this->togglePracticeMode(true);
    }

    void resetLevel() {
        if (on(T::SmartStartpos) && m_startPosObject) applySmartStartpos();
        PlayLayer::resetLevel();
        m_fields->cpTimer = 0.f;
        g.tainted = cheating();
        this->enforceSafeMode();
        if (!cheating() && m_fields->forcedTest && !m_startPosObject) {
            m_isTestMode = false;
            m_fields->forcedTest = false;
            this->updateTestModeLabel();
        }
    }

    // ---- safe mode: any cheat marks the attempt as "test mode", which GD never saves ----
    void enforceSafeMode() {
        if (!cheating()) return;
        g.tainted = true;
        if (!m_isTestMode) {
            m_isTestMode = true;
            m_fields->forcedTest = true;
            this->updateTestModeLabel();
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        this->enforceSafeMode();

        if (!g.selfKill && shouldBlock(this, player, object)) {
            g.deadThisStep = true;
            return;
        }
        PlayLayer::destroyPlayer(player, object);

        g.bestRun = std::max(g.bestRun, (double)this->getCurrentPercent());

        float rt = val(V::RespawnTime);
        bool dead = (m_player1 && m_player1->m_isDead) || (m_player2 && m_player2->m_isDead);
        if (rt > 0.f && dead) {
            this->stopActionByTag(0x10);
            auto seq = CCSequence::create(
                CCDelayTime::create(rt),
                CCCallFunc::create(this, callfunc_selector(PlayLayer::delayedResetLevel)),
                nullptr
            );
            seq->setTag(0x10);
            this->runAction(seq);
        }
    }

    void levelComplete() {
        if (cheating() || g.tainted) {
            m_isTestMode = true;
            if (on(T::SafePopup) && !g.blockedNotified) {
                g.blockedNotified = true;
                Notification::create("Safe Mode: this completion was not saved", NotificationIcon::Warning, 3.f)->show();
            }
        }
        PlayLayer::levelComplete();
    }

    // ---- cosmetic overrides ----
    void updateTimeWarp(float warp) {
        if (on(T::IgnoreWarp)) return;
        PlayLayer::updateTimeWarp(warp);
    }
    void toggleGlitter(bool enable) {
        PlayLayer::toggleGlitter(on(T::NoGlitter) ? false : enable);
    }
    void playGravityEffect(bool flip) {
        if (on(T::NoGravFx)) return;
        PlayLayer::playGravityEffect(flip);
    }
    void showCompleteEffect() {
        if (on(T::NoCompleteFx)) return;
        PlayLayer::showCompleteEffect();
    }
    bool shouldDrawDebugHitboxes() {
        if (on(T::ShowHitboxes)) return true;
        if (on(T::HitboxDeath) && m_player1 && m_player1->m_isDead) return true;
        return PlayLayer::shouldDrawDebugHitboxes();
    }
    bool shouldDrawHitboxTrail() {
        return on(T::HitboxTrail) || PlayLayer::shouldDrawHitboxTrail();
    }
    bool shouldRecordHitboxTrail() {
        return on(T::HitboxTrail) || PlayLayer::shouldRecordHitboxTrail();
    }

    // ---- per-frame work ----
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        this->enforceSafeMode();

        // noclip accuracy bookkeeping
        ++g.frames;
        if (g.deadThisStep) {
            ++g.deadFrames;
            if (!m_fields->prevDead) ++g.noclipDeaths;
        }
        m_fields->prevDead = g.deadThisStep;
        g.deadThisStep = false;

        this->applyVisuals();

        // auto checkpoint
        float interval = val(V::AutoCheckpoint);
        if (interval > 0.f && m_isPracticeMode && m_player1 && !m_player1->m_isDead) {
            m_fields->cpTimer += dt;
            if (m_fields->cpTimer >= interval) {
                m_fields->cpTimer = 0.f;
                this->queueCheckpoint();
            }
        }

        this->updateHud();
    }

    void applyVisuals() {
        auto& h = m_fields->hid;
        hideNode(h[0], m_background, on(T::HideBG));
        hideNode(h[1], m_groundLayer, on(T::HideGround));
        hideNode(h[2], m_groundLayer2, on(T::HideGround2));
        hideNode(h[3], m_middleground, on(T::HideMG));
        hideNode(h[4], m_objectLayer, on(T::HideObjects));

        bool wasHid = h[5].applied || h[6].applied || h[7].applied || h[8].applied || h[9].applied;
        hideNode(h[5], m_attemptLabel, on(T::HideAttempts));
        hideNode(h[6], m_percentageLabel, on(T::HidePercent));
        hideNode(h[7], m_progressBar, on(T::HideProgress));
        hideNode(h[8], m_progressFill, on(T::HideProgress));
        hideNode(h[9], m_statusLabel, on(T::HideStatus));
        bool nowHid = h[5].applied || h[6].applied || h[7].applied || h[8].applied || h[9].applied;
        if (wasHid && !nowHid) {
            // let the game re-apply the player's own progress-bar / percentage settings
            this->toggleProgressbar();
            this->toggleInfoLabel();
        }

        hideNode(h[10], m_player1, on(T::HideP1));
        hideNode(h[11], m_player2, on(T::HideP2));

        PlayerObject* players[2] = {m_player1, m_player2};
        for (int i = 0; i < 2; ++i) {
            auto p = players[i];
            if (!p) continue;
            int b = 12 + i * 7;
            hideNode(h[b + 0], p->m_regularTrail, on(T::HideTrail));
            hideNode(h[b + 1], p->m_waveTrail, on(T::HideWave));
            hideNode(h[b + 2], p->m_shipStreak, on(T::HideShipStreak));
            hideNode(h[b + 3], p->m_iconGlow, on(T::HideGlow));
            hideNode(h[b + 4], p->m_vehicleGlow, on(T::HideGlow));
            hideNode(h[b + 5], p->m_iconSprite, on(T::HideIcons));
            hideNode(h[b + 6], p->m_vehicleSprite, on(T::HideIcons));
        }

        if (m_uiLayer) {
            hideNode(h[26], m_uiLayer->m_pauseBtn, on(T::HidePauseBtn));
            hideNode(h[27], m_uiLayer->m_checkpointMenu, on(T::HideCheckpoints));
        }

        // percent decimals (restore the player's own setting when switched off)
        bool wantDec = on(T::PercentDecimals);
        if (wantDec && !m_fields->decApplied) {
            m_fields->origDec = m_decimalPercentage;
            m_fields->decApplied = true;
        }
        if (wantDec) m_decimalPercentage = true;
        else if (m_fields->decApplied) {
            m_decimalPercentage = m_fields->origDec;
            m_fields->decApplied = false;
        }
    }

    // ---- HUD labels ----
    void createHud() {
        if (!m_uiLayer) return;
        auto l = CCLabelBMFont::create("", "chatFont.fnt");
        l->setZOrder(900);
        m_uiLayer->addChild(l);
        m_fields->hud = l;
    }

    std::string hudText() {
        std::string s;
        auto line = [&](std::string const& t) {
            if (!s.empty()) s += '\n';
            s += t;
        };
        auto p = m_player1;

        if (on(T::LblFps)) line(fmt::format("FPS: {:.0f}", g.fps));
        if (on(T::LblCps)) {
            double now = nowSeconds();
            while (!g.clicks.empty() && now - g.clicks.front() > 1.0) g.clicks.pop_front();
            line(fmt::format("CPS: {}", g.clicks.size()));
        }
        if (on(T::LblClicks)) line(fmt::format("Clicks: {}", m_clicks));
        if (on(T::LblTime)) line(fmt::format("Time: {:.2f}s", m_gameState.m_levelTime));
        if (on(T::LblNoclipAcc)) {
            double acc = g.frames ? 100.0 * (1.0 - (double)g.deadFrames / (double)g.frames) : 100.0;
            line(fmt::format("Noclip Accuracy: {:.2f}%", acc));
        }
        if (on(T::LblNoclipDeaths)) line(fmt::format("Noclip Deaths: {}", g.noclipDeaths));
        if (on(T::LblPercent)) line(fmt::format("{:.2f}%", this->getCurrentPercent()));
        if (p && on(T::LblPos)) line(fmt::format("X: {:.1f}  Y: {:.1f}", p->getPositionX(), p->getPositionY()));
        if (p && on(T::LblVel)) line(fmt::format("Y Vel: {:.2f}", p->m_yVelocity));
        if (p && on(T::LblMode)) {
            char const* m = "Cube";
            if (p->m_isShip) m = "Ship";
            else if (p->m_isBird) m = "UFO";
            else if (p->m_isBall) m = "Ball";
            else if (p->m_isDart) m = "Wave";
            else if (p->m_isRobot) m = "Robot";
            else if (p->m_isSpider) m = "Spider";
            else if (p->m_isSwing) m = "Swing";
            line(fmt::format("Mode: {}", m));
        }
        if (m_level && on(T::LblLevel)) line(std::string(m_level->m_levelName));
        if (m_level && on(T::LblId)) line(fmt::format("ID: {}", m_level->m_levelID.value()));
        if (on(T::LblBest)) line(fmt::format("Best Run: {:.1f}%", g.bestRun));
        if (on(T::LblSession)) line(fmt::format("Session: {}", hms(nowSeconds())));
        if (on(T::LblClock)) line(clockText());
        if (on(T::LblAttempts)) line(fmt::format("Attempt: {}", m_attempts));
        if (on(T::LblSpeed)) line(fmt::format("Speed: {:.2f}x  Split: {}", val(V::Speed), kSplitNames[std::clamp(choice(V::FrameSplit), 0, 3)]));
        if (on(T::LblStartpos)) {
            int i = startposIndex(), n = startposCount();
            line(i < 0 ? fmt::format("Startpos: none ({})", n) : fmt::format("Startpos: {}/{}", i + 1, n));
        }
        if (on(T::LblDual)) line(fmt::format("Dual: {}", m_gameState.m_isDualMode ? "on" : "off"));
        if (p && on(T::LblPlayerSpeed)) line(fmt::format("Player Speed: {:.2f}", p->m_playerSpeed));
        if (on(T::LblObjects)) line(fmt::format("Objects: {}", m_objects ? m_objects->count() : 0));
        return s;
    }

    void updateHud() {
        auto hud = m_fields->hud;
        if (!hud) return;
        double now = nowSeconds();
        if (now - m_fields->lastHud < 0.04) return;
        m_fields->lastHud = now;

        auto text = this->hudText();
        if (text != m_fields->lastText) {
            m_fields->lastText = text;
            hud->setString(text.c_str());
        }
        hud->setVisible(!text.empty());
        if (text.empty()) return;

        auto win = CCDirector::get()->getWinSize();
        int corner = choice(V::HudCorner);
        bool right = corner == 1 || corner == 3;
        bool bottom = corner == 2 || corner == 3;
        hud->setAnchorPoint({right ? 1.f : 0.f, bottom ? 0.f : 1.f});
        hud->setAlignment(right ? kCCTextAlignmentRight : kCCTextAlignmentLeft);
        hud->setPosition({right ? win.width - 6.f : 6.f, bottom ? 6.f : win.height - 6.f});
        hud->setScale(val(V::HudScale) / 100.f);
        hud->setOpacity((GLubyte)std::round(val(V::HudOpacity) * 2.55f));
        hud->setColor(theme::accentSoft());
    }
};
