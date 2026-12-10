// GDBot popup: built with Geode's Popup + GD's own sprites/buttons/togglers.
// Opened from the bottom-left "Bot" button in the pause menu.
#pragma once

#include "bot.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <map>

class BotPopup : public geode::Popup {
public:
    enum Key { kNoclip = 1, kTpsOn, kAcOn, kAcHold, kAutosave, kCorrection, kHud };

    static BotPopup* create() {
        auto p = new BotPopup;
        if (p->init()) {
            p->autorelease();
            return p;
        }
        delete p;
        return nullptr;
    }

protected:
    static constexpr int kTabs = 4;
    static constexpr int kPerPage = 4;

    CCNode* m_tabs[kTabs] = {};
    CCMenu* m_menus[kTabs] = {};
    CCScale9Sprite* m_tabBg[kTabs] = {};
    std::vector<geode::TextInput*> m_inputs[kTabs];
    std::map<int, CCMenuItemToggler*> m_togglers;
    int m_cur = 0;
    bool m_ready = false;

    CCLabelBMFont* m_info = nullptr;
    CCLabelBMFont* m_actions = nullptr;
    CCLabelBMFont* m_frame = nullptr;
    CCLabelBMFont* m_tpsLbl = nullptr;
    ButtonSprite* m_recSpr = nullptr;
    ButtonSprite* m_playSpr = nullptr;
    geode::TextInput* m_nameInput = nullptr;
    geode::TextInput* m_speedInput = nullptr;
    geode::TextInput* m_tpsInput = nullptr;

    CCNode* m_listNode = nullptr;
    int m_page = 0;
    std::string m_search;
    std::string m_selected;
    std::string m_pendingDelete;
    int m_tpsIdx = 0;

    // ---- small builders --------------------------------------------------------------
    CCLabelBMFont* mkLabel(CCNode* parent, std::string const& text, char const* font, float scale,
                           CCPoint pos, CCPoint anchor, ccColor3B col) {
        auto l = CCLabelBMFont::create(text.c_str(), font);
        l->setScale(scale);
        l->setAnchorPoint(anchor);
        l->setPosition(pos);
        l->setColor(col);
        parent->addChild(l);
        return l;
    }

    CCScale9Sprite* mkPanel(CCNode* parent, CCSize size, CCPoint center, ccColor3B col, GLubyte op = 255) {
        auto p = CCScale9Sprite::create("square02b_001.png");
        p->setContentSize(size);
        p->setPosition(center);
        p->setColor(col);
        p->setOpacity(op);
        parent->addChild(p);
        return p;
    }

    ButtonSprite* mkBtn(CCMenu* menu, std::string const& text, char const* tex, CCPoint pos, int w,
                        std::function<void()> fn, float height = 26.f) {
        auto spr = ButtonSprite::create(text.c_str(), w, true, "bigFont.fnt", tex, height, 0.5f);
        auto item = CCMenuItemExt::createSpriteExtra(spr, [fn](CCMenuItemSpriteExtra*) { fn(); });
        item->setPosition(pos);
        menu->addChild(item);
        return spr;
    }

    CCMenuItemSpriteExtra* mkArrow(CCMenu* menu, bool left, CCPoint pos, std::function<void()> fn) {
        auto spr = CCSprite::createWithSpriteFrameName(left ? "edit_leftBtn_001.png" : "edit_rightBtn_001.png");
        spr->setScale(0.8f);
        auto item = CCMenuItemExt::createSpriteExtra(spr, [fn](CCMenuItemSpriteExtra*) { fn(); });
        item->setPosition(pos);
        menu->addChild(item);
        return item;
    }

    geode::TextInput* mkInput(int tab, float w, char const* ph, CCPoint pos, std::string const& init,
                              char const* filter, std::function<void(std::string const&)> cb) {
        auto in = geode::TextInput::create(w, ph, "chatFont.fnt");
        in->setPosition(pos);
        if (filter) in->setFilter(filter);
        in->setString(init);
        in->setCallback([this, cb](std::string const& s) {
            if (m_ready) cb(s);
        });
        in->setEnabled(false);
        m_tabs[tab]->addChild(in);
        m_inputs[tab].push_back(in);
        return in;
    }

    void mkToggle(int tab, int key, CCPoint pos, bool initial) {
        auto t = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(BotPopup::onToggle), 0.6f);
        t->setTag(key);
        t->setPosition(pos);
        t->toggle(initial);
        m_menus[tab]->addChild(t);
        m_togglers[key] = t;
    }

    void defer(std::function<void()> fn) {
        Ref<BotPopup> self = this;
        Loader::get()->queueInMainThread([self, fn]() { fn(); });
    }

    static std::string fmtNum(double v) {
        std::string s = fmt::format("{:.3f}", v);
        while (s.size() > 1 && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
        return s;
    }

    static std::string clip(std::string const& s, size_t n) {
        return s.size() > n ? s.substr(0, n - 1) + "…" : s;
    }

    // ---- construction ------------------------------------------------------------------
    bool init() {
        if (!Popup::init(440.f, 270.f)) return false;
        auto& b = gdbot::Bot::get();
        float W = 440.f, H = 270.f;
        ccColor3B dim{190, 150, 190}, white{255, 240, 255};

        mkLabel(m_mainLayer, "GDBot", "goldFont.fnt", 0.75f, {22.f, H - 22.f}, {0, 0.5f}, white);
        mkLabel(m_mainLayer, "macro recorder  v1.0", "chatFont.fnt", 0.6f, {112.f, H - 24.f}, {0, 0.5f}, dim);

        // sidebar + content backgrounds
        mkPanel(m_mainLayer, {104.f, 188.f}, {64.f, 116.f}, {40, 8, 38});
        mkPanel(m_mainLayer, {306.f, 188.f}, {275.f, 116.f}, {62, 12, 52});

        auto side = CCMenu::create();
        side->setPosition({0, 0});
        m_mainLayer->addChild(side);
        char const* names[kTabs] = {"Main", "Macros", "Hacks", "Settings"};
        for (int i = 0; i < kTabs; i++) {
            auto bg = CCScale9Sprite::create("square02b_001.png");
            bg->setContentSize({92.f, 32.f});
            auto lbl = CCLabelBMFont::create(names[i], "bigFont.fnt");
            lbl->setScale(0.5f);
            lbl->setPosition({46.f, 16.f});
            bg->addChild(lbl);
            m_tabBg[i] = bg;
            auto item = CCMenuItemExt::createSpriteExtra(bg, [this, i](CCMenuItemSpriteExtra*) { showTab(i); });
            item->setPosition({64.f, 190.f - i * 40.f});
            side->addChild(item);
        }

        for (int i = 0; i < kTabs; i++) {
            m_tabs[i] = CCNode::create();
            m_tabs[i]->setPosition({122.f, 22.f});
            m_tabs[i]->setContentSize({306.f, 188.f});
            m_mainLayer->addChild(m_tabs[i]);
            m_menus[i] = CCMenu::create();
            m_menus[i]->setPosition({0, 0});
            m_tabs[i]->addChild(m_menus[i]);
        }

        buildMain(b);
        buildMacros(b);
        buildHacks(b);
        buildSettings(b);

        m_ready = true;
        showTab(0);
        refresh(0.f);
        this->schedule(schedule_selector(BotPopup::refresh), 0.2f);
        return true;
    }

    void buildMain(gdbot::Bot& b) {
        ccColor3B dim{190, 150, 190}, white{255, 240, 255};
        auto t = m_tabs[0];
        auto menu = m_menus[0];

        mkPanel(t, {290.f, 26.f}, {153.f, 168.f}, {30, 5, 28});
        m_info = mkLabel(t, "No macro loaded", "bigFont.fnt", 0.4f, {14.f, 168.f}, {0, 0.5f}, white);

        mkBtn(menu, "Disable", "GJ_button_04.png", {56.f, 134.f}, 86, [] {
            gdbot::act::stop();
            gdbot::note("GDBot: stopped");
        });
        m_recSpr = mkBtn(menu, "Record", "GJ_button_02.png", {153.f, 134.f}, 86, [this] {
            if (gdbot::act::record()) closeAndResume();
        });
        m_playSpr = mkBtn(menu, "Play", "GJ_button_03.png", {250.f, 134.f}, 86, [this] {
            if (gdbot::act::replay()) closeAndResume();
        });

        mkBtn(menu, "Continue", "GJ_button_01.png", {56.f, 98.f}, 86, [this] {
            if (gdbot::act::cont()) closeAndResume();
        });
        mkBtn(menu, "Save", "GJ_button_04.png", {153.f, 98.f}, 86, [] { gdbot::act::saveNow(); });
        mkBtn(menu, "Clear", "GJ_button_04.png", {250.f, 98.f}, 86, [] { gdbot::act::clear(); });

        mkLabel(t, "NAME", "bigFont.fnt", 0.35f, {12.f, 64.f}, {0, 0.5f}, dim);
        m_nameInput = mkInput(0, 170.f, "macro name", {132.f, 64.f}, b.name,
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-",
            [](std::string const& s) {
                gdbot::Bot::get().name = s;
                (void)Mod::get()->setSettingValue<std::string>("macro-name", s);
            });
        mkLabel(t, ".gdbm", "chatFont.fnt", 0.6f, {224.f, 64.f}, {0, 0.5f}, dim);

        mkPanel(t, {290.f, 36.f}, {153.f, 24.f}, {30, 5, 28});
        mkLabel(t, "ACTIONS", "bigFont.fnt", 0.25f, {60.f, 33.f}, {0.5f, 0.5f}, dim);
        mkLabel(t, "FRAME", "bigFont.fnt", 0.25f, {153.f, 33.f}, {0.5f, 0.5f}, dim);
        mkLabel(t, "TPS", "bigFont.fnt", 0.25f, {246.f, 33.f}, {0.5f, 0.5f}, dim);
        m_actions = mkLabel(t, "0", "bigFont.fnt", 0.4f, {60.f, 16.f}, {0.5f, 0.5f}, white);
        m_frame = mkLabel(t, "0", "bigFont.fnt", 0.4f, {153.f, 16.f}, {0.5f, 0.5f}, white);
        m_tpsLbl = mkLabel(t, "240", "bigFont.fnt", 0.4f, {246.f, 16.f}, {0.5f, 0.5f}, white);
    }

    void buildMacros(gdbot::Bot& b) {
        auto t = m_tabs[1];
        auto menu = m_menus[1];
        mkInput(1, 160.f, "Search", {92.f, 168.f}, "", nullptr, [this](std::string const& s) {
            m_search = s;
            m_page = 0;
            defer([this] { rebuildList(); });
        });
        mkBtn(menu, "Import", "GJ_button_01.png", {240.f, 168.f}, 72, [this] {
            Ref<BotPopup> self = this;
            gdbot::act::importMacro([self] { self->defer([self] { self->rebuildList(); }); });
        });
        m_listNode = CCNode::create();
        t->addChild(m_listNode);
        rebuildList();
    }

    void rebuildList() {
        m_listNode->removeAllChildren();
        auto& b = gdbot::Bot::get();
        ccColor3B white{255, 240, 255}, dim{190, 150, 190};

        std::vector<std::string> names;
        for (auto const& n : b.listMacros()) {
            if (m_search.empty()) { names.push_back(n); continue; }
            std::string a = n, q = m_search;
            std::transform(a.begin(), a.end(), a.begin(), ::tolower);
            std::transform(q.begin(), q.end(), q.begin(), ::tolower);
            if (a.find(q) != std::string::npos) names.push_back(n);
        }
        int pages = std::max(1, (int)((names.size() + kPerPage - 1) / kPerPage));
        m_page = std::clamp(m_page, 0, pages - 1);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_listNode->addChild(menu);

        if (names.empty()) {
            mkLabel(m_listNode, "no macros found", "chatFont.fnt", 0.8f, {153.f, 100.f}, {0.5f, 0.5f}, dim);
        }
        for (int i = 0; i < kPerPage; i++) {
            size_t idx = (size_t)m_page * kPerPage + i;
            if (idx >= names.size()) break;
            std::string name = names[idx];
            float y = 136.f - i * 30.f;
            bool sel = name == m_selected;
            mkPanel(m_listNode, {290.f, 24.f}, {153.f, y}, sel ? ccColor3B{120, 30, 100} : ccColor3B{36, 6, 32});
            mkLabel(m_listNode, clip(name, 20), "bigFont.fnt", 0.38f, {14.f, y}, {0, 0.5f}, white);

            mkBtn(menu, "Load", "GJ_button_01.png", {196.f, y}, 40, [this, name] {
                m_selected = name;
                gdbot::act::loadNamed(name);
                m_nameInput->setString(name);
                defer([this] { rebuildList(); });
            }, 22.f);
            mkBtn(menu, "Export", "GJ_button_03.png", {238.f, y}, 44, [name] {
                gdbot::act::exportMacro(name);
            }, 22.f);
            bool pending = m_pendingDelete == name;
            mkBtn(menu, pending ? "Sure?" : "Del", "GJ_button_02.png", {280.f, y}, 40, [this, name] {
                if (m_pendingDelete == name) {
                    bool ok = gdbot::Bot::get().deleteMacro(name);
                    m_pendingDelete.clear();
                    gdbot::note(ok ? "GDBot: deleted " + name : "GDBot: couldn't delete " + name,
                        ok ? NotificationIcon::Success : NotificationIcon::Error);
                }
                else m_pendingDelete = name; // tap again to confirm
                defer([this] { rebuildList(); });
            }, 22.f);
        }

        mkArrow(menu, true, {110.f, 14.f}, [this] { m_page--; m_pendingDelete.clear(); defer([this] { rebuildList(); }); });
        mkArrow(menu, false, {196.f, 14.f}, [this] { m_page++; m_pendingDelete.clear(); defer([this] { rebuildList(); }); });
        mkLabel(m_listNode, fmt::format("{}/{}", m_page + 1, pages), "bigFont.fnt", 0.35f, {153.f, 14.f}, {0.5f, 0.5f}, white);
    }

    void buildHacks(gdbot::Bot& b) {
        ccColor3B white{255, 240, 255}, dim{190, 150, 190};
        auto t = m_tabs[2];
        auto menu = m_menus[2];
        static constexpr float kTpsPresets[] = {240, 360, 480, 1000, 2000, 6000, 10000, 100000, 1000000, 5000000};
        constexpr int nPresets = sizeof(kTpsPresets) / sizeof(float);

        // Noclip
        mkLabel(t, "Noclip", "bigFont.fnt", 0.45f, {12.f, 168.f}, {0, 0.5f}, white);
        mkToggle(2, kNoclip, {284.f, 168.f}, b.noclip);

        // TPS bypass
        mkLabel(t, "TPS Bypass", "bigFont.fnt", 0.45f, {12.f, 138.f}, {0, 0.5f}, white);
        mkToggle(2, kTpsOn, {284.f, 138.f}, b.tpsOn);
        m_tpsInput = mkInput(2, 78.f, "240", {190.f, 138.f}, fmtNum(b.tps), "0123456789.",
            [this](std::string const& s) {
                auto& bb = gdbot::Bot::get();
                if (bb.mode != gdbot::Mode::Off) { gdbot::note("GDBot: TPS is locked while recording/replaying"); return; }
                double v = std::strtod(s.c_str(), nullptr);
                if (v >= 10.0 && v <= 5'000'000.0) {
                    bb.tps = (float)v;
                    Mod::get()->setSavedValue<double>("tps", v);
                }
            });
        auto cycleTps = [this, nPresets](int d) {
            auto& bb = gdbot::Bot::get();
            if (bb.mode != gdbot::Mode::Off) { gdbot::note("GDBot: TPS is locked while recording/replaying"); return; }
            m_tpsIdx = (m_tpsIdx + d + nPresets) % nPresets;
            bb.tps = kTpsPresets[m_tpsIdx];
            Mod::get()->setSavedValue<double>("tps", (double)bb.tps);
            m_tpsInput->setString(fmtNum(bb.tps));
        };
        mkArrow(menu, true, {132.f, 138.f}, [cycleTps] { cycleTps(-1); });
        mkArrow(menu, false, {248.f, 138.f}, [cycleTps] { cycleTps(+1); });

        // Speedhack
        mkLabel(t, "Speedhack", "bigFont.fnt", 0.45f, {12.f, 108.f}, {0, 0.5f}, white);
        m_speedInput = mkInput(2, 78.f, "1.0", {190.f, 108.f}, fmtNum(gdbot::g_speed.load()), "0123456789.",
            [](std::string const& s) {
                double v = std::strtod(s.c_str(), nullptr);
                if (v >= 0.05 && v <= 10.0) gdbot::setSpeed((float)v);
            });
        auto stepSpeed = [this](float d) {
            gdbot::setSpeed(std::round((gdbot::g_speed.load() + d) * 100.f) / 100.f);
            m_speedInput->setString(fmtNum(gdbot::g_speed.load()));
        };
        mkArrow(menu, true, {132.f, 108.f}, [stepSpeed] { stepSpeed(-0.1f); });
        mkArrow(menu, false, {248.f, 108.f}, [stepSpeed] { stepSpeed(+0.1f); });
        mkBtn(menu, "1x", "GJ_button_04.png", {284.f, 108.f}, 30, [this] {
            gdbot::setSpeed(1.f);
            m_speedInput->setString("1");
        }, 22.f);

        // Autoclicker
        mkLabel(t, "Autoclicker", "bigFont.fnt", 0.45f, {12.f, 78.f}, {0, 0.5f}, white);
        mkToggle(2, kAcOn, {284.f, 78.f}, b.acOn);
        mkLabel(t, "Hold ms", "bigFont.fnt", 0.3f, {12.f, 50.f}, {0, 0.5f}, dim);
        mkInput(2, 62.f, "15", {92.f, 50.f}, fmtNum(b.acHoldMs), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.001 && v <= 100000.0) {
                gdbot::Bot::get().acHoldMs = v;
                Mod::get()->setSavedValue<double>("ac-hold-ms", v);
            }
        });
        mkLabel(t, "Release ms", "bigFont.fnt", 0.3f, {136.f, 50.f}, {0, 0.5f}, dim);
        mkInput(2, 62.f, "3", {238.f, 50.f}, fmtNum(b.acRelMs), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.001 && v <= 100000.0) {
                gdbot::Bot::get().acRelMs = v;
                Mod::get()->setSavedValue<double>("ac-rel-ms", v);
            }
        });
        mkLabel(t, "Only while holding", "bigFont.fnt", 0.3f, {12.f, 22.f}, {0, 0.5f}, dim);
        mkToggle(2, kAcHold, {284.f, 22.f}, b.acHold);
        mkLabel(t, "(1 ms timings need a TPS of 1000+)", "chatFont.fnt", 0.5f, {154.f, 22.f}, {0, 0.5f}, dim);
    }

    void buildSettings(gdbot::Bot& b) {
        ccColor3B white{255, 240, 255}, dim{190, 150, 190};
        auto t = m_tabs[3];
        mkLabel(t, "Autosave macros", "bigFont.fnt", 0.45f, {12.f, 168.f}, {0, 0.5f}, white);
        mkToggle(3, kAutosave, {284.f, 168.f}, b.autosave);
        mkLabel(t, "Replay correction", "bigFont.fnt", 0.45f, {12.f, 138.f}, {0, 0.5f}, white);
        mkToggle(3, kCorrection, {284.f, 138.f}, b.correction);
        mkLabel(t, "Correction tolerance", "bigFont.fnt", 0.45f, {12.f, 108.f}, {0, 0.5f}, white);
        mkInput(3, 70.f, "0.01", {246.f, 108.f}, fmtNum(b.tolerance), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.0 && v <= 5.0) {
                gdbot::Bot::get().tolerance = v;
                (void)Mod::get()->setSettingValue<double>("tolerance", v);
            }
        });
        mkLabel(t, "Show status text", "bigFont.fnt", 0.45f, {12.f, 78.f}, {0, 0.5f}, white);
        mkToggle(3, kHud, {284.f, 78.f}, b.showStatus);
        mkLabel(t, "Macros are stored in the mod's save folder (macros/).", "chatFont.fnt", 0.55f,
            {12.f, 40.f}, {0, 0.5f}, dim);
    }

    // ---- behaviour -----------------------------------------------------------------------
    void closeAndResume() {
        // close the popup, then resume the paused game so the run starts right away
        this->onClose(nullptr);
        gdbot::act::resumeGame();
    }

    void showTab(int i) {
        m_cur = i;
        for (int t = 0; t < kTabs; t++) {
            bool on = t == i;
            m_tabs[t]->setVisible(on);
            m_menus[t]->setEnabled(on);
            for (auto in : m_inputs[t]) in->setEnabled(on);
            m_tabBg[t]->setColor(on ? ccColor3B{20, 110, 70} : ccColor3B{70, 14, 60});
        }
    }

    void onToggle(CCObject* sender) {
        auto t = static_cast<CCMenuItemToggler*>(sender);
        bool v = !t->isToggled(); // callback runs before the state flips
        auto& b = gdbot::Bot::get();
        switch (t->getTag()) {
            case kNoclip: gdbot::act::setNoclip(v); break;
            case kTpsOn:
                if (b.mode != gdbot::Mode::Off) { gdbot::note("GDBot: TPS is locked while recording/replaying"); break; }
                b.tpsOn = v;
                Mod::get()->setSavedValue<bool>("tps-on", v);
                break;
            case kAcOn:
                b.acOn = v;
                Mod::get()->setSavedValue<bool>("ac-on", v);
                break;
            case kAcHold:
                b.acHold = v;
                Mod::get()->setSavedValue<bool>("ac-hold-mode", v);
                break;
            case kAutosave:
                b.autosave = v;
                (void)Mod::get()->setSettingValue<bool>("autosave", v);
                break;
            case kCorrection:
                b.correction = v;
                (void)Mod::get()->setSettingValue<bool>("correction", v);
                break;
            case kHud:
                b.showStatus = v;
                (void)Mod::get()->setSettingValue<bool>("show-status", v);
                break;
        }
    }

    void refresh(float) {
        auto& b = gdbot::Bot::get();
        auto pl = PlayLayer::get();
        std::string state = b.mode == gdbot::Mode::Record ? "RECORDING"
                          : b.mode == gdbot::Mode::Replay ? "REPLAYING" : "";
        if (b.macro.frames.empty() && b.macro.inputs.empty()) {
            m_info->setString(state.empty() ? "No macro loaded" : state.c_str());
        }
        else {
            m_info->setString(clip(fmt::format("{}{}  {}f", state.empty() ? "" : state + "  ", b.name,
                b.macro.frames.size() * b.macro.stride), 34).c_str());
        }
        m_actions->setString(fmt::format("{}", b.macro.presses() + b.macro.releases()).c_str());
        m_frame->setString(fmt::format("{}", pl ? (uint32_t)pl->m_gameState.m_currentProgress : 0u).c_str());
        m_tpsLbl->setString(fmtNum(b.effectiveTps()).c_str());

        auto dimC = ccColor3B{120, 120, 120}, full = ccColor3B{255, 255, 255};
        m_recSpr->setColor(b.mode == gdbot::Mode::Record ? full : dimC);
        m_playSpr->setColor(b.mode == gdbot::Mode::Replay ? full : dimC);

        // keep togglers in sync with real state (also reverts locked toggles)
        auto sync = [this](int key, bool v) {
            auto it = m_togglers.find(key);
            if (it != m_togglers.end() && it->second->isToggled() != v) it->second->toggle(v);
        };
        sync(kNoclip, b.noclip); sync(kTpsOn, b.tpsOn); sync(kAcOn, b.acOn); sync(kAcHold, b.acHold);
        sync(kAutosave, b.autosave); sync(kCorrection, b.correction); sync(kHud, b.showStatus);
    }
};
