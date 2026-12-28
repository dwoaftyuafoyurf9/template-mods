// Show Trajectory. A hidden copy of the player is stepped with the game's own physics and
// collision code, and its path is drawn. Nothing it touches may change the level.
// White = no new input. Green = click on this frame. Bright green = click when the next orb
// comes into range. Approach (hidden PlayerObject + muted effects) as used by other open-source
// trajectory mods, e.g. kaledagoat/Starry-Projection.
#pragma once

#include "bot.hpp"
#include "counter.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/EnhancedGameObject.hpp>
#include <Geode/modify/RingObject.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <unordered_set>

using namespace geode::prelude;

namespace gdbot::traj {

    inline bool simulating = false;
    inline bool dead = false;   // the copy died
    inline bool halted = false; // reached something that can't be predicted
    inline PlayerObject* current = nullptr;
    inline std::unordered_set<void*> used; // orbs / pads / portals the copy has used in this run

    inline float updateDt = 0.f, collisionDt = 0.f; // copied from the real player's ticks
    inline bool haveCollisionDt = false;

    inline Ref<CCLayer> hidden;
    inline Ref<CCDrawNode> nodes[2];      // [0] green path, [1] white and orb paths
    inline CCDrawNode* draw = nullptr;    // the one being drawn into
    inline bool otherTurn = false;
    inline Ref<PlayerObject> ghosts[2];
    inline PlayLayer* owner = nullptr;

    inline int length() { return Mod::get()->getSavedValue<int>("traj-len", 0); } // 0 = off

    inline bool isGhost(PlayerObject const* p) { return simulating && p == current; }

    inline void detach() {
        for (auto& n : nodes) {
            if (n) n->removeFromParent();
            n = nullptr;
        }
        if (hidden) hidden->removeFromParent();
        for (auto& g : ghosts) g = nullptr;
        draw = nullptr;
        hidden = nullptr;
        owner = nullptr;
        used.clear();
    }

    inline void clear() {
        for (auto& n : nodes) if (n) n->clear();
    }

    inline bool attach(PlayLayer* pl) {
        if (owner == pl && ghosts[0] && ghosts[1] && nodes[0] && nodes[1]) return true;
        detach();
        hidden = CCLayer::create();
        hidden->setVisible(false);
        pl->addChild(hidden, -1000);
        for (auto& g : ghosts) {
            g = PlayerObject::create(1, 1, pl, hidden, true);
            if (!g) { detach(); return false; }
            g->setVisible(false);
            hidden->addChild(g);
        }
        for (int i = 0; i < 2; i++) {
            nodes[i] = CCDrawNode::create();
            pl->m_objectLayer->addChild(nodes[i], 9999 - i); // green on top
        }
        owner = pl;
        return true;
    }

    inline void clearCollisions(PlayerObject* p) {
        p->m_collisionLogTop->removeAllObjects();
        p->m_collisionLogBottom->removeAllObjects();
        p->m_collisionLogLeft->removeAllObjects();
        p->m_collisionLogRight->removeAllObjects();
        p->m_lastCollisionTop = p->m_lastCollisionBottom = -1;
        p->m_lastCollisionLeft = p->m_lastCollisionRight = -1;
    }

    // make the copy move exactly like the real player would
    inline void sync(PlayerObject* g, PlayerObject* real) {
        g->copyAttributes(real);
        // switch modes off first, then on, so two are never active at once
        if (g->m_isShip && !real->m_isShip) g->toggleFlyMode(false, true);
        if (g->m_isBird && !real->m_isBird) g->toggleBirdMode(false, true);
        if (g->m_isBall && !real->m_isBall) g->toggleRollMode(false, true);
        if (g->m_isDart && !real->m_isDart) g->toggleDartMode(false, true);
        if (g->m_isRobot && !real->m_isRobot) g->toggleRobotMode(false, true);
        if (g->m_isSpider && !real->m_isSpider) g->toggleSpiderMode(false, true);
        if (g->m_isSwing && !real->m_isSwing) g->toggleSwingMode(false, true);
        if (!g->m_isShip && real->m_isShip) g->toggleFlyMode(true, true);
        if (!g->m_isBird && real->m_isBird) g->toggleBirdMode(true, true);
        if (!g->m_isBall && real->m_isBall) g->toggleRollMode(true, true);
        if (!g->m_isDart && real->m_isDart) g->toggleDartMode(true, true);
        if (!g->m_isRobot && real->m_isRobot) g->toggleRobotMode(true, true);
        if (!g->m_isSpider && real->m_isSpider) g->toggleSpiderMode(true, true);
        if (!g->m_isSwing && real->m_isSwing) g->toggleSwingMode(true, true);

        if ((real->m_vehicleSize < 0.9f) != (g->m_vehicleSize < 0.9f)) {
            g->togglePlayerScale(real->m_vehicleSize < 0.9f, true);
        }
        if (g->m_isUpsideDown != real->m_isUpsideDown) g->flipGravity(real->m_isUpsideDown, true);

        g->m_position = real->m_position;
        g->setPosition(real->getPosition());
        g->m_yVelocity = real->m_yVelocity;
        g->m_isOnGround = real->m_isOnGround;
        g->m_isOnSlope = real->m_isOnSlope;
        g->m_wasOnSlope = real->m_wasOnSlope;
        g->m_gravityMod = real->m_gravityMod;
        g->m_playerSpeed = real->m_playerSpeed;
        g->m_isGoingLeft = real->m_isGoingLeft;
        g->m_isSideways = real->m_isSideways;
        g->m_holdingButtons = real->m_holdingButtons;
        g->m_jumpBuffered = real->m_jumpBuffered;
        g->m_wasJumpBuffered = real->m_wasJumpBuffered;
        g->m_stateRingJump = real->m_stateRingJump;
        g->m_ringJumpedSincePress = real->m_ringJumpedSincePress;
        g->m_touchedRings = real->m_touchedRings;
        g->m_usedRings = real->m_usedRings;
        g->m_isDead = false;
        g->m_touchingRings->removeAllObjects(); // start with the orbs the player is touching now
        for (auto ring : CCArrayExt<CCObject*>(real->m_touchingRings)) g->m_touchingRings->addObject(ring);
        clearCollisions(g);
    }

    inline void line(CCPoint a, CCPoint b, float width, ccColor4F color) {
        if (ccpDistance(a, b) > 0.01f && ccpDistance(a, b) < 120.f) draw->drawSegment(a, b, width, color);
    }

    // Simulate one path. pressAt: tick the button is pressed on (1 = this frame, 0 = never).
    // Only segments from tick drawFrom are drawn. Returns the first tick an orb is in range.
    inline int run(PlayLayer* pl, PlayerObject* g, PlayerObject* real, int pressAt, int drawFrom,
                   float width, ccColor4F color) {
        current = g;
        used.clear();
        dead = halted = false;
        sync(g, real);
        int orbTick = 0;
        auto prev = g->getPosition();
        int const ticks = length();

        for (int t = 1; t <= ticks && !dead && !halted; t++) {
            if (t == pressAt) {
                auto held = g->m_holdingButtons.find((int)PlayerButton::Jump);
                if (held != g->m_holdingButtons.end() && held->second) g->releaseButton(PlayerButton::Jump);
                if (drawFrom > 1) draw->drawDot(g->getPosition(), 3.f, color); // where to click the orb
                g->pushButton(PlayerButton::Jump);
            }
            g->update(updateDt);
            if (!dead) {
                clearCollisions(g);
                pl->checkCollisions(g, collisionDt, false);
            }
            if (!dead) g->updateRotation(updateDt);

            auto pos = g->getPosition();
            if (t >= drawFrom) line(prev, pos, width, color);
            prev = pos;
            if (!orbTick && t < ticks && g->m_touchingRings->count() > 0) orbTick = t + 1;
        }
        if (dead && pressAt >= 0) draw->drawDot(prev, 2.2f, ccColor4F{1.f, 0.2f, 0.2f, 1.f});
        return orbTick;
    }

    // once per rendered frame: the green path one frame, the other paths the next
    inline void update(PlayLayer* pl) {
        if (length() <= 0 || count::active() || !pl->m_player1 || pl->m_player1->m_isDead
            || pl->m_isPlatformer || updateDt <= 0.f || !haveCollisionDt) {
            clear();
            return;
        }
        if (!attach(pl)) return;
        otherTurn = !otherTurn;
        draw = nodes[otherTurn ? 1 : 0];
        draw->clear();

        simulating = true;
        PlayerObject* reals[2] = {pl->m_player1, pl->m_gameState.m_isDualMode ? pl->m_player2 : nullptr};
        for (int i = 0; i < 2; i++) {
            auto real = reals[i];
            if (!real || real->m_isDashing) continue; // a dash in progress can't be copied
            auto g = ghosts[i].data();

            if (!otherTurn) {
                run(pl, g, real, 1, 1, 0.8f, ccColor4F{0.1f, 0.85f, 0.2f, 0.9f});
                continue;
            }
            auto held = real->m_holdingButtons.find((int)PlayerButton::Jump);
            bool holding = held != real->m_holdingButtons.end() && held->second;
            bool orbNow = real->m_touchingRings->count() > 0;

            int orbTick = run(pl, g, real, 0, 1, 0.45f, ccColor4F{0.6f, 0.6f, 0.6f, 0.6f});
            // an orb further ahead: show where clicking it on its first frame would go
            if (orbTick > 1 && !orbNow && !holding) {
                run(pl, g, real, orbTick, orbTick, 0.8f, ccColor4F{0.45f, 1.f, 0.45f, 1.f});
            }
        }
        simulating = false;
        current = nullptr;
        used.clear();
    }

    inline bool unpredictable(GameObjectType t) {
        switch (t) {
            case GameObjectType::ShipPortal: case GameObjectType::CubePortal: case GameObjectType::BallPortal:
            case GameObjectType::UfoPortal: case GameObjectType::WavePortal: case GameObjectType::RobotPortal:
            case GameObjectType::SpiderPortal: case GameObjectType::SwingPortal: case GameObjectType::DualPortal:
            case GameObjectType::SoloPortal: case GameObjectType::TeleportPortal: case GameObjectType::TeleportOrb:
            case GameObjectType::CustomRing:
                return true;
            default:
                return false;
        }
    }

    inline bool portal(GameObjectType t) {
        return unpredictable(t) || t == GameObjectType::InverseGravityPortal || t == GameObjectType::NormalGravityPortal
            || t == GameObjectType::GravityTogglePortal || t == GameObjectType::MiniSizePortal
            || t == GameObjectType::RegularSizePortal;
    }

    inline bool collidable(GameObjectType t) {
        switch (t) {
            case GameObjectType::Solid: case GameObjectType::Hazard: case GameObjectType::AnimatedHazard:
            case GameObjectType::Slope: case GameObjectType::YellowJumpPad: case GameObjectType::PinkJumpPad:
            case GameObjectType::GravityPad: case GameObjectType::RedJumpPad: case GameObjectType::SpiderPad:
            case GameObjectType::YellowJumpRing: case GameObjectType::PinkJumpRing:
            case GameObjectType::GravityRing: case GameObjectType::GreenRing: case GameObjectType::DropRing:
            case GameObjectType::RedJumpRing: case GameObjectType::DashRing:
            case GameObjectType::GravityDashRing: case GameObjectType::SpiderOrb:
                return true;
            default:
                return false;
        }
    }

} // namespace gdbot::traj

// ------------------------------------------------------------------ hooks
// Outside a simulation every one of these passes straight through to the game.
namespace traj = gdbot::traj;

class $modify(TrajGameLayer, GJBaseGameLayer) {
    void collisionCheckObjects(PlayerObject* player, std::vector<GameObject*>* objects, int count, float dt) {
        if (!traj::isGhost(player) || !objects) {
            return GJBaseGameLayer::collisionCheckObjects(player, objects, count, dt);
        }
        static std::vector<GameObject*> allowed; // reused, so no allocation on every tick
        allowed.clear();
        int n = std::min<int>(count, (int)objects->size());
        for (int i = 0; i < n; i++) {
            auto obj = (*objects)[i];
            if (!obj) continue;
            auto type = obj->m_objectType;
            if (traj::collidable(type)) { allowed.push_back(obj); continue; }
            if (!traj::portal(type) || !player->getObjectRect().intersectsRect(obj->getObjectRect())) continue;
            // gravity and size portals are applied to the copy only; other portals end the line
            if (type == GameObjectType::InverseGravityPortal) player->flipGravity(true, true);
            else if (type == GameObjectType::NormalGravityPortal) player->flipGravity(false, true);
            else if (type == GameObjectType::GravityTogglePortal) {
                if (traj::used.insert(obj).second) player->flipGravity(!player->m_isUpsideDown, true);
            }
            else if (type == GameObjectType::MiniSizePortal) player->togglePlayerScale(true, true);
            else if (type == GameObjectType::RegularSizePortal) player->togglePlayerScale(false, true);
            else if (traj::unpredictable(type)) traj::halted = true;
        }
        GJBaseGameLayer::collisionCheckObjects(player, &allowed, (int)allowed.size(), dt);
    }

    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        if (!traj::simulating && !gdbot::count::active() && player && player == m_player1) {
            traj::collisionDt = dt;
            traj::haveCollisionDt = true;
        }
        return GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
    }

    void playerTouchedRing(PlayerObject* player, RingObject* ring) {
        if (traj::simulating && (!traj::isGhost(player) || traj::unpredictable(ring->m_objectType))) return;
        GJBaseGameLayer::playerTouchedRing(player, ring);
    }

    void playerTouchedTrigger(PlayerObject* player, EffectGameObject* object) {
        if (!traj::simulating) GJBaseGameLayer::playerTouchedTrigger(player, object);
    }

    void gameEventTriggered(GJGameEvent event, int material, int playerID) {
        if (!traj::simulating) GJBaseGameLayer::gameEventTriggered(event, material, playerID);
    }

    void flipGravity(PlayerObject* player, bool flip, bool noEffects) {
        if (traj::simulating) {
            if (traj::isGhost(player)) player->flipGravity(flip, true);
            return;
        }
        GJBaseGameLayer::flipGravity(player, flip, noEffects);
    }
};

class $modify(TrajEnhancedObject, EnhancedGameObject) {
    void activatedByPlayer(PlayerObject* player) {
        if (traj::simulating) { traj::used.insert(static_cast<EnhancedGameObject*>(this)); return; }
        EnhancedGameObject::activatedByPlayer(player);
    }

    bool hasBeenActivatedByPlayer(PlayerObject* player) {
        if (traj::simulating && traj::used.count(static_cast<EnhancedGameObject*>(this))) return true;
        return EnhancedGameObject::hasBeenActivatedByPlayer(player);
    }
};

class $modify(TrajRing, RingObject) {
    void powerOnObject(int state) {
        if (!traj::simulating) RingObject::powerOnObject(state);
    }
    void spawnCircle() {
        if (!traj::simulating) RingObject::spawnCircle();
    }
};

class $modify(TrajObject, GameObject) {
    void playShineEffect() {
        if (!traj::simulating) GameObject::playShineEffect();
    }
};

class $modify(TrajStreak, HardStreak) {
    void addPoint(CCPoint point) {
        if (!traj::simulating) HardStreak::addPoint(point);
    }
};

class $modify(TrajPlayer, PlayerObject) {
    void update(float dt) {
        if (!traj::simulating && !gdbot::count::active() && dt > 0.f) {
            if (auto pl = PlayLayer::get(); pl && pl->m_player1 == this) traj::updateDt = dt;
        }
        PlayerObject::update(dt);
    }
    void ringJump(RingObject* ring, bool skipCheck) {
        if (traj::simulating && ring && traj::unpredictable(ring->m_objectType)) { traj::halted = true; return; }
        PlayerObject::ringJump(ring, skipCheck);
    }
    void incrementJumps() {
        if (!traj::simulating) PlayerObject::incrementJumps();
    }
    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (!traj::simulating) PlayerObject::playSpiderDashEffect(from, to);
    }
    void spawnCircle() {
        if (!traj::simulating) PlayerObject::spawnCircle();
    }
    void spawnPortalCircle(ccColor3B color, float radius) {
        if (!traj::simulating) PlayerObject::spawnPortalCircle(color, radius);
    }
    void playBumpEffect(int type, GameObject* object) {
        if (!traj::simulating) PlayerObject::playBumpEffect(type, object);
    }
    void tryPlaceCheckpoint() {
        if (!traj::simulating) PlayerObject::tryPlaceCheckpoint();
    }
};

class $modify(TrajPlayLayer, PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        this->schedule(schedule_selector(TrajPlayLayer::trajectoryFrame)); // once per rendered frame
    }
    void trajectoryFrame(float) { traj::update(this); }

    void resetLevel() {
        traj::clear();
        PlayLayer::resetLevel();
    }
    void onQuit() {
        traj::detach();
        traj::updateDt = 0.f;
        traj::haveCollisionDt = false;
        PlayLayer::onQuit();
    }
};
