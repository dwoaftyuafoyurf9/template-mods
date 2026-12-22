// Entry points: Tab key, main-menu button, pause-menu button.
#include "Core.hpp"

#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

using namespace geode::prelude;
using namespace code;

static void addCodeButton(CCNode* parent, CCObject* target, SEL_MenuHandler cb) {
    if (!on(T::ShowButton)) return;
    auto win = CCDirector::get()->getWinSize();
    auto menu = CCMenu::create();
    menu->setID("code-menu"_spr);
    menu->setPosition({0, 0});
    auto item = CCMenuItemSpriteExtra::create(codeButtonSprite(), target, cb);
    item->setID("code-button"_spr);
    item->setPosition({40.f, win.height - 16.f});
    menu->addChild(item);
    parent->addChild(menu, 1000);
}

class $modify(CodeMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        addCodeButton(this, this, menu_selector(CodeMenuLayer::onCode));
        return true;
    }
    void onCode(CCObject*) { toggleMenu(); }
};

class $modify(CodePauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        addCodeButton(this, this, menu_selector(CodePauseLayer::onCode));
    }
    void onCode(CCObject*) { toggleMenu(); }
};

class $modify(CodeKeys, CCKeyboardDispatcher) {
    bool dispatchKeyboardMSG(enumKeyCodes key, bool down, bool repeat, double timestamp) {
        if (down && !repeat) {
            if (key == KEY_Tab) {
                toggleMenu();
                return true;
            }
            if (!menuOpen() && PlayLayer::get() && on(T::StartposSwitch)) {
                if (key == KEY_Q) { switchStartpos(-1); return true; }
                if (key == KEY_E) { switchStartpos(+1); return true; }
            }
        }
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down, repeat, timestamp);
    }
};
