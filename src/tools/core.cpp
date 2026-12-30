#include "hacks.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/CCScheduler.hpp>

static AddHack speed_add({"Global", "speed", "Speedhack", nullptr, nullptr, "speed", .1f, 3.f});
static AddHack icons_add({"Global", "icons", "Unlock all icons"});
static AddHack colors_add({"Global", "colors", "Unlock all colors"});
static AddHack noclip_add({"Player", "noclip", "Noclip", nullptr, nullptr, "noclip-from", 0, 100});
static AddHack nomirror_add({"Player", "nomirror", "No mirror portal"});
static AddHack nodeath_add({"Player", "nodeath", "No death effect"});
static AddHack noplayer_add({"Player", "noplayer", "Hide player"});
static AddHack notrail_add({"Player", "notrail", "No wave trail"});
static AddHack hitboxes_add({"Visual", "hitboxes", "Show hitboxes"});
static AddHack noshake_add({"Visual", "noshake", "No camera shake"});
static AddHack noattempts_add({"Visual", "noattempts", "Hide attempts"});
static AddHack nobar_add({"Visual", "nobar", "Hide progress bar"});
static AddHack nopercent_add({"Visual", "nopercent", "Hide percentage"});
static AddHack decimals_add({"Visual", "decimals", "Decimal percent"});
static AddHack fps_add({"Labels", "fps", "FPS counter"});
static AddHack info_add({"Labels", "info", "Player info"});
static AddHack cps_add({"Labels", "cps", "CPS counter"});
static AddHack clock_add({"Labels", "clock", "Clock"});
static AddHack accuracy_add({"Labels", "accuracy", "Noclip accuracy"});

// Safe mode: an attempt that used a cheat is treated as test mode, even if the cheat is turned off later
class $modify(SafePlayLayer, PlayLayer) {
    struct Fields { bool tainted = false; };
    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->tainted = cheating();
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (cheating()) m_fields->tainted = true;
        if (on("noclip") && object != m_anticheatSpike && this->getCurrentPercent() >= Mod::get()->getSettingValue<int64_t>("noclip-from")) { st::hit = true; return; }
        bool was = m_isTestMode;
        if (m_fields->tainted) m_isTestMode = true;
        PlayLayer::destroyPlayer(player, object);
        m_isTestMode = was;
    }
    void levelComplete() {
        bool was = m_isTestMode;
        if (m_fields->tainted || cheating()) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = was;
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (cheating()) m_fields->tainted = true;
        if (m_attemptLabel) m_attemptLabel->setVisible(!on("noattempts"));
        if (on("noplayer")) {
            if (m_player1) m_player1->setVisible(false);
            if (m_player2) m_player2->setVisible(false);
        }
    }
};

class $modify(CorePlayer, PlayerObject) {
    void playDeathEffect() {
        if (!on("nodeath")) PlayerObject::playDeathEffect();
    }
};
class $modify(CoreBase, GJBaseGameLayer) {
    void shakeCamera(float duration, float strength, float interval) {
        if (!on("noshake")) GJBaseGameLayer::shakeCamera(duration, strength, interval);
    }
};
class $modify(CoreManager, GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        return on("icons") || GameManager::isIconUnlocked(id, type);
    }
    bool isColorUnlocked(int id, UnlockType type) {
        return on("colors") || GameManager::isColorUnlocked(id, type);
    }
};
class $modify(CoreScheduler, CCScheduler) {
    void update(float dt) {
        if (on("speed") && PlayLayer::get()) dt *= static_cast<float>(Mod::get()->getSettingValue<double>("speed"));
        CCScheduler::update(dt);
    }
};

