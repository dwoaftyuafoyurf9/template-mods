#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/Notification.hpp>

using namespace geode::prelude;

static bool isEnabled() { return Mod::get()->getSavedValue<bool>("enabled", true); }
static int window() {
    return std::clamp(Mod::get()->getSavedValue<int>("window", 16), 2, 32);
}

// Ticks to survive after the (delayed) click before it counts as saved
constexpr int SAFE_TICKS = 60;

struct State {
    bool watching = false;  // a temporary checkpoint is on the stack
    bool rewind = false;    // death caught, rewind after this update
    bool internal = false;  // input or reset caused by this mod
    int tick = 0;           // ticks since the watched click
    int delay = 0;          // delay currently being tried
    int held = -1;          // how long the click was held, -1 = still held
    int button = 1;
    bool player1 = true;
};
static State s;

static void dropCheckpoint() {
    auto pl = PlayLayer::get();
    if (s.watching && pl) pl->removeCheckpoint(false);
    s.watching = false;
    s.rewind = false;
}

static void press(GJBaseGameLayer* layer, bool down) {
    s.internal = true;
    layer->handleButton(down, s.button, s.player1);
    s.internal = false;
}

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool player1) {
        auto pl = PlayLayer::get();
        bool active = !s.internal && pl && static_cast<GJBaseGameLayer*>(pl) == this
            && pl->m_isPracticeMode && isEnabled() && button == 1;
        if (!active) return GJBaseGameLayer::handleButton(down, button, player1);

        // During a retry the mod owns the input; only note the release
        if (s.watching && s.delay > 0) {
            if (player1 == s.player1 && !down && s.held < 0) {
                s.held = s.tick;
                if (s.tick > s.delay) GJBaseGameLayer::handleButton(down, button, player1);
            }
            return;
        }

        if (down) {
            dropCheckpoint();
            if (auto cp = pl->createCheckpoint()) {
                pl->storeCheckpoint(cp); // saved BEFORE the click happens
                s = State{ .watching = true, .button = button, .player1 = player1 };
            }
        }
        else if (s.watching && s.held < 0 && player1 == s.player1) {
            s.held = s.tick;
        }
        GJBaseGameLayer::handleButton(down, button, player1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (s.watching && !s.rewind && PlayLayer::get()) {
            if (s.delay > 0) {
                if (s.tick == s.delay) press(this, true);
                // keep the same hold length, shifted by the delay
                if (s.held >= 0 && s.tick == s.delay + std::max(s.held, 1)) press(this, false);
            }
            s.tick++;
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(PlayLayer) {
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (object == m_anticheatSpike || !s.watching || !m_isPracticeMode)
            return PlayLayer::destroyPlayer(player, object);
        if (s.rewind) return;
        if (s.delay < window()) {
            s.rewind = true; // not safe to reset in the middle of collisions
            return;
        }
        dropCheckpoint(); // nothing worked: die normally
        PlayLayer::destroyPlayer(player, object);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!s.watching) return;

        if (s.rewind) {
            s.internal = true;
            this->resetLevel(); // loads the temporary checkpoint
            s.internal = false;
            s.rewind = false;
            s.delay++;
            s.tick = 0;
            press(this, false);
        }
        else if (s.tick > s.delay + SAFE_TICKS) {
            if (s.delay > 0) {
                Notification::create(
                    fmt::format("Saved! +{} frames", s.delay), NotificationIcon::Success, 0.6f
                )->show();
            }
            dropCheckpoint();
        }
    }

    void resetLevel() {
        if (!s.internal) dropCheckpoint();
        PlayLayer::resetLevel();
    }

    void onQuit() {
        s = State{};
        PlayLayer::onQuit();
    }
};

class CorrectorPopup : public geode::Popup {
    CCLabelBMFont* m_value = nullptr;
    Slider* m_slider = nullptr;

    void panel(CCSize size, CCPoint pos, ccColor3B color, int z) {
        auto bg = cocos2d::extension::CCScale9Sprite::create("square02b_001.png");
        bg->setContentSize(size);
        bg->setPosition(pos);
        bg->setColor(color);
        m_mainLayer->addChild(bg, z);
    }

    void label(char const* text, char const* font, float scale, CCPoint pos) {
        auto l = CCLabelBMFont::create(text, font);
        l->setScale(scale);
        l->setPosition(pos);
        m_mainLayer->addChild(l);
    }

    bool init() {
        if (!Popup::init(300.f, 200.f)) return false;
        m_bgSprite->setVisible(false);
        panel({300.f, 200.f}, {150.f, 100.f}, {24, 26, 40}, -2);
        panel({270.f, 40.f}, {150.f, 135.f}, {44, 48, 72}, -1);
        panel({270.f, 80.f}, {150.f, 66.f}, {44, 48, 72}, -1);
        this->setTitle("Click Corrector");

        label("Enabled", "bigFont.fnt", 0.5f, {100.f, 135.f});
        auto toggle = CCMenuItemToggler::createWithStandardSprites(
            this, menu_selector(CorrectorPopup::onToggle), 0.7f);
        toggle->toggle(isEnabled());
        toggle->setPosition({230.f, 135.f});
        m_buttonMenu->addChild(toggle);

        m_value = CCLabelBMFont::create("", "goldFont.fnt");
        m_value->setScale(0.7f);
        m_value->setPosition({150.f, 87.f});
        m_mainLayer->addChild(m_value);

        m_slider = Slider::create(this, menu_selector(CorrectorPopup::onSlider), 0.9f);
        m_slider->setPosition({150.f, 58.f});
        m_slider->setValue((window() - 2) / 30.f);
        m_mainLayer->addChild(m_slider);

        label("Practice mode only", "chatFont.fnt", 0.6f, {150.f, 37.f});
        this->refresh();
        return true;
    }

    void refresh() {
        m_value->setString(fmt::format("Max delay: {} frames", window()).c_str());
    }

    void onToggle(CCObject*) {
        // the saved value is flipped here; the sprite flips itself
        Mod::get()->setSavedValue("enabled", !isEnabled());
        dropCheckpoint();
    }

    void onSlider(CCObject*) {
        float v = std::clamp(m_slider->getThumb()->getValue(), 0.f, 1.f);
        Mod::get()->setSavedValue("window", 2 + static_cast<int>(std::round(v * 30.f)));
        this->refresh();
    }

public:
    static CorrectorPopup* create() {
        auto ret = new CorrectorPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(CorrectorPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // Own menu, so the button does not depend on Node IDs
        auto menu = CCMenu::create();
        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("CC"), this, menu_selector(CorrectorPause::onCorrector));
        button->setID("open-button"_spr);
        menu->addChild(button);
        auto size = CCDirector::get()->getWinSize();
        menu->setPosition({size.width - 35.f, size.height / 2.f});
        this->addChild(menu, 100);
    }

    void onCorrector(CCObject*) {
        CorrectorPopup::create()->show();
    }
};
