#pragma once
#include <Geode/ui/ScrollLayer.hpp>
#include <algorithm>
#include "hacks.hpp"

class ModMenu;
static ModMenu* g_menu = nullptr;

struct Item { char const* tab; std::string key; char const* name; char const* setting = nullptr; float min = 0, max = 0; };

static std::vector<Item> const& items() {
    static std::vector<Item> list = {
        {"Replay","!save","Save"},
        {"Replay","!load","Load"},
        {"Profile","!profile","Edit profile"}};
    static bool added = false;
    if (!added) { added = true; for (auto& h : hacks()) list.push_back({h.tab, h.key, h.name, h.setting, h.min, h.max});
        std::sort(list.begin(), list.end(), [](Item const& a, Item const& b) {
            return geode::utils::string::toLower(std::string(a.name)) < geode::utils::string::toLower(std::string(b.name));
        });
    }
    return list;
}

static void paint(CCScale9Sprite* bg, bool active) {
    bg->setColor(active ? ccColor3B{170, 30, 65} : ccColor3B{255, 255, 255});
    bg->setOpacity(active ? 230 : 35);
}
static CCScale9Sprite* box(CCSize size, bool active) {
    auto bg = CCScale9Sprite::create("square02b_001.png");
    bg->setContentSize({size.width * 2, size.height * 2});
    bg->setScale(.5f);
    paint(bg, active);
    return bg;
}
static CCMenuItemSpriteExtra* hit(char const* text, CCSize size, std::function<void()> action) {
    auto node = CCNode::create();
    node->setContentSize(size);
    auto label = CCLabelBMFont::create(text, "chatFont.fnt");
    label->limitLabelWidth(size.width - 14.f, .7f, .1f);
    label->setAnchorPoint({0.f, .5f});
    label->setPosition({10.f, size.height / 2});
    node->addChild(label);
    auto item = CCMenuItemExt::createSpriteExtra(node, [action](auto) { action(); });
    item->m_scaleMultiplier = 1.06f;
    return item;
}
static float readSetting(Item const& i) {
    if (i.max > 10) return static_cast<float>(Mod::get()->getSettingValue<int64_t>(i.setting));
    return static_cast<float>(Mod::get()->getSettingValue<double>(i.setting));
}
static std::string showSetting(Item const& i) {
    return i.max > 10 ? fmt::format("{:.0f}%", readSetting(i)) : fmt::format("{:.2f}x", readSetting(i));
}

class ModMenu : public Popup {
    std::string m_tab = "Global", m_query, m_open;
    ScrollLayer* m_scroll = nullptr;
    CCScale9Sprite* m_pill = nullptr;
    Slider* m_slider = nullptr;
    CCLabelBMFont* m_value = nullptr;
    Item m_edit{};

    bool init() override {
        if (!Popup::init(440.f, 280.f, "square02b_001.png")) return false;
        m_bgSprite->setColor({80, 8, 28});
        m_bgSprite->setOpacity(190);
        m_closeBtn->setVisible(false);
        auto cross = CCNode::create();
        cross->setContentSize({24.f, 24.f});
        auto lines = CCDrawNode::create();
        lines->drawDot({12.f, 12.f}, 11.f, {.67f, .12f, .25f, .9f});
        lines->drawSegment({8.f, 8.f}, {16.f, 16.f}, 1.3f, {1.f, 1.f, 1.f, 1.f});
        lines->drawSegment({8.f, 16.f}, {16.f, 8.f}, 1.3f, {1.f, 1.f, 1.f, 1.f});
        cross->addChild(lines);
        auto close = CCMenuItemExt::createSpriteExtra(cross, [this](auto) { this->onClose(nullptr); });
        close->setPosition({418.f, 258.f});
        m_buttonMenu->addChild(close);
        auto gem = CCDrawNode::create();
        CCPoint points[] = {{12, 260}, {17, 267}, {29, 267}, {34, 260}, {23, 248}};
        gem->drawPolygon(points, 5, {.75f, .12f, .3f, 1.f}, 1.f, {1.f, 1.f, 1.f, .6f});
        m_mainLayer->addChild(gem);
        auto title = CCLabelBMFont::create("Maroon Menu", "bigFont.fnt");
        title->setScale(.55f);
        title->setAnchorPoint({0.f, .5f});
        title->setPosition({40.f, 258.f});
        m_mainLayer->addChild(title);
        auto search = TextInput::create(140.f, "Search", "chatFont.fnt");
        search->setScale(.8f);
        search->setPosition({320.f, 258.f});
        search->setCallback([this](auto const& text) { m_query = std::string(text); rebuild(false); });
        m_mainLayer->addChild(search);
        m_pill = box({80.f, 26.f}, true);
        m_pill->setPosition({50.f, 220.f});
        m_mainLayer->addChild(m_pill);
        float y = 220.f;
        std::vector<std::string> tabs = {"Global", "Player", "Visual", "World", "Labels", "Replay", "Profile"};
        for (auto& i : items()) if (std::find(tabs.begin(), tabs.end(), i.tab) == tabs.end()) tabs.push_back(i.tab);
        float gap = std::min(32.f, 210.f / (tabs.size() - 1));
        for (auto const& tab : tabs) {
            auto button = hit(tab.c_str(), {80.f, std::min(26.f, gap)}, [this, tab, y, search] {
                m_tab = tab;
                m_open.clear();
                m_query.clear();
                search->setString("");
                m_pill->stopAllActions();
                m_pill->runAction(CCEaseSineOut::create(CCMoveTo::create(.18f, {50.f, y})));
                rebuild(true);
            });
            button->setPosition({50.f, y});
            m_buttonMenu->addChild(button);
            y -= gap;
        }
        m_scroll = ScrollLayer::create({332.f, 226.f});
        m_scroll->ignoreAnchorPointForPosition(false);
        m_scroll->setAnchorPoint({.5f, .5f});
        m_scroll->setPosition({264.f, 123.f});
        m_mainLayer->addChild(m_scroll);
        rebuild(true);
        return true;
    }

    void later() {
        queueInMainThread([self = Ref<ModMenu>(this)] { self->rebuild(false); });
    }

    void press(std::string const& key, CCScale9Sprite* bg) {
        if (key == "!save") return botFile(true);
        if (key == "!load") return botFile(false);
        if (key == "!profile") return SetupPopup::create()->show();
        bool value = !on(key.c_str());
        Mod::get()->setSavedValue(key, value);
        paint(bg, value);
        if (value && (key == "record" || key == "play")) {
            Mod::get()->setSavedValue(key == "record" ? "play" : "record", false);
            later();
        }
    }

    void onSlider(CCObject*) {
        if (!m_slider) return;
        float v = m_edit.min + m_slider->getValue() * (m_edit.max - m_edit.min);
        if (m_edit.max > 10) Mod::get()->setSettingValue<int64_t>(m_edit.setting, std::lround(v));
        else Mod::get()->setSettingValue<double>(m_edit.setting, std::round(v * 20) / 20.0);
        m_value->setString(showSetting(m_edit).c_str());
    }

    void rebuild(bool animate) {
        auto content = m_scroll->m_contentLayer;
        content->removeAllChildren();
        m_slider = nullptr;
        struct Spot { Item const* item; float x, top; bool wide; };
        std::vector<Spot> spots;
        float used = 0;
        int col = 0;
        auto query = geode::utils::string::toLower(m_query);
        for (auto& item : items()) {
            bool match = query.empty() ? m_tab == item.tab
                : geode::utils::string::toLower(std::string(item.name)).find(query) != std::string::npos;
            if (!match) continue;
            bool wide = item.key == m_open;
            if (wide && col) { used += 36; col = 0; }
            spots.push_back({&item, col * 168.f, used, wide});
            if (wide) used += 68;
            else if (++col == 2) { col = 0; used += 36; }
        }
        if (col) used += 36;
        float height = std::max(226.f, used);
        content->setContentSize({332.f, height});
        for (auto& spot : spots) {
            auto& item = *spot.item;
            float w = spot.wide ? 330.f : 162.f, h = spot.wide ? 62.f : 30.f, row = h - 15.f;
            auto card = CCNode::create();
            card->setContentSize({w, h});
            card->setAnchorPoint({.5f, .5f});
            card->setPosition({spot.x + w / 2, height - spot.top - h / 2});
            auto bg = box({w, h}, item.key[0] != '!' && on(item.key.c_str()));
            bg->setPosition({w / 2, h / 2});
            card->addChild(bg);
            auto menu = CCMenu::create();
            menu->setPosition({0.f, 0.f});
            card->addChild(menu);
            float main = item.setting ? w - 30.f : w;
            auto button = hit(item.name, {main, 30.f}, [this, key = item.key, bg] { press(key, bg); });
            button->setPosition({main / 2, row});
            menu->addChild(button);
            if (item.setting) {
                auto arrow = hit(spot.wide ? "^" : "v", {30.f, 30.f}, [this, key = item.key] {
                    m_open = m_open == key ? std::string() : key;
                    later();
                });
                arrow->setPosition({w - 15.f, row});
                menu->addChild(arrow);
            }
            if (spot.wide) {
                m_edit = item;
                m_slider = Slider::create(this, menu_selector(ModMenu::onSlider), .8f);
                m_slider->setPosition({130.f, 16.f});
                m_slider->setValue((readSetting(item) - item.min) / (item.max - item.min));
                card->addChild(m_slider);
                m_value = CCLabelBMFont::create(showSetting(item).c_str(), "chatFont.fnt");
                m_value->setScale(.7f);
                m_value->setPosition({285.f, 16.f});
                card->addChild(m_value);
            }
            if (animate) {
                card->setScale(.85f);
                card->runAction(CCEaseBackOut::create(CCScaleTo::create(.25f, 1.f)));
            }
            content->addChild(card);
        }
        m_scroll->moveToTop();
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
