#include <Geode/Geode.hpp>
#include <Geode/ui/OverlayManager.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/CCScheduler.hpp>
#ifdef GEODE_IS_ANDROID
#include <android/sensor.h>
#include <android/looper.h>
#endif
#include "common.hpp"


// ---------- Profile setup ----------
class SetupPopup : public Popup {
    TextInput* m_name = nullptr;
    TextInput* m_date = nullptr;
    bool init() {
        if (!Popup::init(300.f, 190.f)) return false;
        this->setTitle("Welcome! Set up your profile");
        m_name = TextInput::create(220.f, "Your name");
        m_name->setString(Mod::get()->getSavedValue<std::string>("name", ""));
        m_mainLayer->addChildAtPosition(m_name, Anchor::Center, {0, 28});
        m_date = TextInput::create(220.f, "Birth date: YYYY-MM-DD");
        m_date->setFilter("0123456789-");
        m_date->setString(Mod::get()->getSavedValue<std::string>("birth", ""));
        m_mainLayer->addChildAtPosition(m_date, Anchor::Center, {0, -14});
        auto save = CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Save"), [this](auto) { this->save(); });
        m_buttonMenu->addChildAtPosition(save, Anchor::Bottom, {0, 28});
        return true;
    }
    void save() {
        std::string name = m_name->getString(), date = m_date->getString();
        int y = 0, m = 0, d = 0;
        bool ok = date.size() == 10 && std::sscanf(date.c_str(), "%4d-%2d-%2d", &y, &m, &d) == 3;
        int const days[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
        ok = ok && y >= 1900 && y <= 2026 && m >= 1 && m <= 12 && d >= 1 && d <= days[m - 1] && (m != 2 || d < 29 || leap);
        if (name.empty() || !ok) {
            FLAlertLayer::create("Check again", "Enter a name and a real date (YYYY-MM-DD).", "OK")->show();
            return;
        }
        Mod::get()->setSavedValue("name", name);
        Mod::get()->setSavedValue("birth", date);
        this->onClose(nullptr);
    }
public:
    static SetupPopup* create() {
        auto ret = new SetupPopup();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

static void greet() {
    auto name = Mod::get()->getSavedValue<std::string>("name", "");
    if (name.empty()) return SetupPopup::create()->show();
    auto birth = Mod::get()->getSavedValue<std::string>("birth", "");
    int y = 0, m = 0, d = 0;
    if (std::sscanf(birth.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return;
    std::time_t t = std::time(nullptr);
    std::tm now = *std::localtime(&t);
    int year = now.tm_year + 1900;
    bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (m == 2 && d == 29 && !leap) d = 28;
    if (now.tm_mon + 1 != m || now.tm_mday != d) return;
    if (Mod::get()->getSavedValue<int>("greeted", 0) == year) return;
    Mod::get()->setSavedValue("greeted", year);
    FLAlertLayer::create("Happy Birthday!", "Have a great day, " + name + "!", "Thanks")->show();
}

// ---------- Menu ----------
class ModMenu;
static ModMenu* g_menu = nullptr;

class ModMenu : public Popup {
    bool init() {
        if (!Popup::init(370.f, 250.f, "square02b_001.png")) return false;
        m_bgSprite->setColor({110, 10, 35});
        m_bgSprite->setOpacity(200);
        this->setTitle("Maroon Menu");
        char const* items[][2] = {
            {"noclip","Noclip"}, {"speed","Speedhack"}, {"hitboxes","Show hitboxes"}, {"nomirror","No mirror portal"},
            {"nodeath","No death effect"}, {"noshake","No camera shake"}, {"noattempts","Hide attempts"}, {"noplayer","Hide player"},
            {"icons","Unlock all icons"}, {"colors","Unlock all colors"},
            {"record","Bot: record"}, {"play","Bot: play"}, {"framefix","Bot: frame fix"}, {"autopractice","Auto practice"},
            {"nobar","Hide progress bar"}, {"nopercent","Hide percentage"}, {"decimals","Decimal percent"}, {"notrail","No wave trail"},
            {"fps","FPS counter"}, {"info","Player info (dev)"}, {"cps","CPS counter"}, {"clock","Clock"}, {"accuracy","Noclip accuracy"}};
        std::vector<CCMenu*> pages;
        int i = 0;
        for (auto& item : items) {
            if (i % 10 == 0) {
                auto page = CCMenu::create();
                page->setPosition({0.f, 0.f});
                page->setVisible(i == 0);
                m_mainLayer->addChild(page);
                pages.push_back(page);
            }
            std::string key = item[0];
            float x = 34.f + (i % 2) * 175.f;
            float y = 190.f - ((i % 10) / 2) * 32.f;
            auto toggle = CCMenuItemExt::createTogglerWithStandardSprites(.65f, [key](CCMenuItemToggler* t) {
                Mod::get()->setSavedValue(key, !t->isToggled());
            });
            toggle->toggle(on(key.c_str()));
            toggle->setPosition({x, y});
            pages.back()->addChild(toggle);
            auto label = CCLabelBMFont::create(item[1], "bigFont.fnt");
            label->setAnchorPoint({0.f, .5f});
            label->setPosition({x + 18.f, y});
            label->limitLabelWidth(130.f, .45f, .1f);
            pages.back()->addChild(label);
            ++i;
        }
        auto button = [this](char const* text, float x, std::function<void()> action) {
            auto sprite = ButtonSprite::create(text);
            sprite->setScale(.65f);
            auto item = CCMenuItemExt::createSpriteExtra(sprite, [action](auto) { action(); });
            item->setPosition({x, 28.f});
            m_buttonMenu->addChild(item);
        };
        button("Next", 45.f, [pages, n = size_t(0)]() mutable {
            pages[n]->setVisible(false);
            n = (n + 1) % pages.size();
            pages[n]->setVisible(true);
        });
        button("Save bot", 135.f, [] { botFile(true); });
        button("Load bot", 230.f, [] { botFile(false); });
        auto profile = CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Me"), [](auto) {
            SetupPopup::create()->show();
        });
        profile->setPosition({320.f, 28.f});
        m_buttonMenu->addChild(profile);
        return true;
    }
public:
    ~ModMenu() override { if (g_menu == this) g_menu = nullptr; }
    void onClose(CCObject* sender) override {
        g_menu = nullptr;
        Popup::onClose(sender);
    }
    static void toggleMenu() {
        if (g_menu) return g_menu->onClose(nullptr);
        auto ret = new ModMenu();
        if (!ret->init()) { delete ret; return; }
        ret->autorelease();
        g_menu = ret;
        ret->show();
    }
};

// ---------- Floating circle, shake, readouts ----------
class Fab : public CCLayer {
    CCNode* m_circle = nullptr;
    CCLabelBMFont* m_text = nullptr;
    CCPoint m_start;
    bool m_dragged = false;
    float m_fps = 60.f, m_cooldown = 0.f;
#ifdef GEODE_IS_ANDROID
    ASensorEventQueue* m_queue = nullptr;
#endif
    bool init() override {
        if (!CCLayer::init()) return false;
        auto draw = CCDrawNode::create();
        draw->drawDot({0, 0}, 18.f, {.45f, .03f, .13f, .75f});
        auto letter = CCLabelBMFont::create("M", "bigFont.fnt");
        letter->setScale(.6f);
        m_circle = CCNode::create();
        m_circle->addChild(draw);
        m_circle->addChild(letter);
        m_circle->setPosition({30.f, CCDirector::get()->getWinSize().height / 2});
        this->addChild(m_circle);
        m_text = CCLabelBMFont::create("", "chatFont.fnt");
        m_text->setAnchorPoint({0.f, 1.f});
        m_text->setPosition({4.f, CCDirector::get()->getWinSize().height - 4.f});
        this->addChild(m_text);
        this->setTouchEnabled(true);
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchPriority(-600);
        this->scheduleUpdate();
#ifdef GEODE_IS_ANDROID
        auto manager = ASensorManager_getInstance();
        auto sensor = ASensorManager_getDefaultSensor(manager, ASENSOR_TYPE_ACCELEROMETER);
        if (sensor) {
            auto looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
            m_queue = ASensorManager_createEventQueue(manager, looper, 3, nullptr, nullptr);
            ASensorEventQueue_enableSensor(m_queue, sensor);
            ASensorEventQueue_setEventRate(m_queue, sensor, 50000);
        }
#endif
        return true;
    }
    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (g_menu || ccpDistance(touch->getLocation(), m_circle->getPosition()) > 22.f) return false;
        m_start = touch->getLocation();
        m_dragged = false;
        m_circle->runAction(CCScaleTo::create(.1f, .85f));
        return true;
    }
    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (ccpDistance(touch->getLocation(), m_start) > 6.f) m_dragged = true;
        if (!m_dragged) return;
        auto size = CCDirector::get()->getWinSize();
        auto p = touch->getLocation();
        m_circle->setPosition({std::clamp(p.x, 18.f, size.width - 18.f), std::clamp(p.y, 18.f, size.height - 18.f)});
    }
    void ccTouchEnded(CCTouch*, CCEvent*) override {
        m_circle->runAction(CCEaseBackOut::create(CCScaleTo::create(.25f, 1.f)));
        if (!m_dragged) ModMenu::toggleMenu();
    }
    void ccTouchCancelled(CCTouch*, CCEvent*) override { m_circle->setScale(1.f); }
    void update(float dt) override {
        m_cooldown -= dt;
#ifdef GEODE_IS_ANDROID
        ASensorEvent e;
        while (m_queue && ASensorEventQueue_getEvents(m_queue, &e, 1) > 0) {
            auto a = e.acceleration;
            if (a.x * a.x + a.y * a.y + a.z * a.z > 625.f && m_cooldown <= 0.f) {
                m_cooldown = 1.f;
                if (!g_menu) ModMenu::toggleMenu();
            }
        }
#endif
        if (dt > 0.f) m_fps += (1.f / dt - m_fps) * .05f;
        std::string text;
        if (on("fps")) text += fmt::format("FPS {:.0f}\n", m_fps);
        auto pl = PlayLayer::get();
        if (on("info") && pl && pl->m_player1) {
            auto p = pl->m_player1;
            text += fmt::format("X {:.1f}  Y {:.1f}\nY vel {:.2f}\n{:.2f}%",
                p->getPositionX(), p->getPositionY(), p->m_yVelocity, pl->getCurrentPercent());
        }
        while (!st::clicks.empty() && seconds() - st::clicks.front() > 1.0) st::clicks.pop_front();
        if (on("cps")) text += fmt::format("\nCPS {}", st::clicks.size());
        if (on("clock")) { std::time_t t = std::time(nullptr); char buf[9]; std::strftime(buf, sizeof(buf), "%H:%M:%S", std::localtime(&t)); text += fmt::format("\n{}", buf); }
        if (on("accuracy") && st::total) text += fmt::format("\nAccuracy {:.2f}%", 100.0 * (st::total - st::bad) / st::total);
        if (cheating()) text += "\nSAFE MODE";
        m_text->setString(text.c_str());
    }
public:
    static Fab* create() {
        auto ret = new Fab();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

// ---------- Hooks ----------
class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        static bool started = false;
        if (!started) {
            started = true;
            OverlayManager::get()->addChild(Fab::create());
            queueInMainThread([] { greet(); });
        }
        return true;
    }
};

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

class $modify(PlayerObject) {
    void playDeathEffect() {
        if (!on("nodeath")) PlayerObject::playDeathEffect();
    }
};
class $modify(GJBaseGameLayer) {
    void shakeCamera(float duration, float strength, float interval) {
        if (!on("noshake")) GJBaseGameLayer::shakeCamera(duration, strength, interval);
    }
};
class $modify(GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        return on("icons") || GameManager::isIconUnlocked(id, type);
    }
    bool isColorUnlocked(int id, UnlockType type) {
        return on("colors") || GameManager::isColorUnlocked(id, type);
    }
};
class $modify(CCScheduler) {
    void update(float dt) {
        if (on("speed") && PlayLayer::get()) dt *= static_cast<float>(Mod::get()->getSettingValue<double>("speed"));
        CCScheduler::update(dt);
    }
};

$on_mod(Loaded) {
    listenForKeybindSettingPresses("open-menu", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) ModMenu::toggleMenu();
    });
}
