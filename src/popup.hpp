// GDBot popup: built with Geode's Popup + GD's own sprites/buttons/togglers.
// Opened from the bottom-left "Bot" button in the pause menu.
#pragma once

#include "bot.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <map>

class BotPopup : public geode::Popup {
public:
    enum Key { kNoclip = 1, kTpsOn, kAcOn, kAcHold, kAutosave, kCorrection, kHud, kSpeedOn };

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
    // layout
    static constexpr float W = 480.f, H = 282.f;
    static constexpr float CW = 336.f, CH = 200.f; // content area (per tab)
    static constexpr int kTabs = 4;
    static constexpr int kPerPage = 4;

    // palette (the GD button sprites are tinted, ToastyReplay style)
    static constexpr ccColor3B cGrey{255, 255, 255};
    static constexpr ccColor3B cGreen{70, 200, 110};
    static constexpr ccColor3B cMaroon{215, 50, 125};
    static constexpr ccColor3B cPurple{165, 70, 225};
    static constexpr ccColor3B cRed{225, 70, 70};
    static constexpr ccColor3B cBlue{70, 140, 240};

    CCNode* m_tabs[kTabs] = {};
    CCMenu* m_menus[kTabs] = {};
    CCScale9Sprite* m_tabBg[kTabs] = {};
    std::vector<geode::TextInput*> m_inputs[kTabs];
    std::map<int, CCMenuItemToggler*> m_togglers;
    int m_cur = 0;
    bool m_ready = false;

    CCLabelBMFont* m_section = nullptr;
    CCLabelBMFont* m_info = nullptr;
    CCLabelBMFont* m_actions = nullptr;
    CCLabelBMFont* m_frame = nullptr;
    CCLabelBMFont* m_tpsLbl = nullptr;
    CCLabelBMFont* m_sideMode = nullptr;
    CCLabelBMFont* m_sideSpeed = nullptr;
    ButtonSprite* m_recSpr = nullptr;
    ButtonSprite* m_playSpr = nullptr;
    geode::TextInput* m_nameInput = nullptr;
    geode::TextInput* m_speedInput = nullptr;
    geode::TextInput* m_tpsInput = nullptr;

    CCNode* m_listNode = nullptr;
    int m_page = 0;
    std::string m_search;
    std::string m_selected;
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

    // NOTE: GD's ButtonSprite renders ~14 units wider than the width you request.
    ButtonSprite* mkBtn(CCMenu* menu, std::string const& text, ccColor3B tint, CCPoint pos, int w,
                        std::function<void()> fn, float height = 28.f) {
        auto spr = ButtonSprite::create(text.c_str(), w, true, "bigFont.fnt", "GJ_button_04.png", height, 0.5f);
        spr->setColor(tint);
        auto item = CCMenuItemExt::createSpriteExtra(spr, [fn](CCMenuItemSpriteExtra*) { fn(); });
        item->setPosition(pos);
        menu->addChild(item);
        return spr;
    }

    CCMenuItemSpriteExtra* mkIconBtn(CCMenu* menu, char const* frame, CCPoint pos, float scale,
                                     std::function<void()> fn) {
        auto spr = CCSprite::createWithSpriteFrameName(frame);
        spr->setScale(scale);
        auto item = CCMenuItemExt::createSpriteExtra(spr, [fn](CCMenuItemSpriteExtra*) { fn(); });
        item->setPosition(pos);
        menu->addChild(item);
        return item;
    }

    CCMenuItemSpriteExtra* mkArrow(CCMenu* menu, bool left, CCPoint pos, std::function<void()> fn) {
        return mkIconBtn(menu, left ? "edit_leftBtn_001.png" : "edit_rightBtn_001.png", pos, 0.8f, fn);
    }

    // dark bar behind one row of controls (label on the left, controls on the right)
    void mkRow(int tab, float y, std::string const& label) {
        mkPanel(m_tabs[tab], {320.f, 28.f}, {CW / 2, y}, {36, 6, 32});
        mkLabel(m_tabs[tab], label, "bigFont.fnt", 0.42f, {14.f, y}, {0, 0.5f}, {255, 240, 255});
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
        auto t = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(BotPopup::onToggle), 0.65f);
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
        return s.size() > n ? s.substr(0, n - 1) + "..." : s;
    }

    static ccColor3B scaled(ccColor3B c, float f) {
        return {(GLubyte)(c.r * f), (GLubyte)(c.g * f), (GLubyte)(c.b * f)};
    }

    // ---- construction ------------------------------------------------------------------
    bool init() {
        if (!Popup::init(W, H)) return false;
        auto& b = gdbot::Bot::get();
        ccColor3B dim{225, 175, 225}, white{255, 245, 255};

        // close button on the top-right, like ToastyReplay
        if (m_closeBtn && m_buttonMenu) {
            Ref<CCNode> keep = m_closeBtn; // v6: m_closeBtn is a geode::Button
            m_closeBtn->removeFromParent();
            m_buttonMenu->addChildAtPosition(m_closeBtn, geode::Anchor::TopRight, {-4.f, -4.f});
        }

        // header: title, version, separator, section title
        mkLabel(m_mainLayer, "GDBot", "goldFont.fnt", 0.8f, {22.f, H - 22.f}, {0, 0.5f}, white);
        mkLabel(m_mainLayer, "macro recorder  v1.0", "chatFont.fnt", 0.75f, {118.f, H - 24.f}, {0, 0.5f}, dim);
        auto sep = CCLayerColor::create(ccc4(150, 20, 140, 220), W - 44.f, 3.f);
        sep->setPosition({22.f, H - 39.f});
        m_mainLayer->addChild(sep);
        m_section = mkLabel(m_mainLayer, "Macro Controls", "goldFont.fnt", 0.55f,
            {136.f, H - 51.f}, {0, 0.5f}, white);

        // sidebar + content backgrounds
        mkPanel(m_mainLayer, {108.f, 200.f}, {68.f, 116.f}, {40, 8, 38});
        mkPanel(m_mainLayer, {CW, 200.f}, {130.f + CW / 2, 116.f}, {62, 12, 52});

        auto side = CCMenu::create();
        side->setPosition({0, 0});
        m_mainLayer->addChild(side);
        char const* names[kTabs] = {"Main", "Macros", "Hacks", "Settings"};
        for (int i = 0; i < kTabs; i++) {
            auto bg = CCScale9Sprite::create("square02b_001.png");
            bg->setContentSize({96.f, 30.f});
            auto lbl = CCLabelBMFont::create(names[i], "bigFont.fnt");
            lbl->setScale(0.48f);
            lbl->setPosition({48.f, 15.f});
            bg->addChild(lbl);
            m_tabBg[i] = bg;
            auto item = CCMenuItemExt::createSpriteExtra(bg, [this, i](CCMenuItemSpriteExtra*) { showTab(i); });
            item->setPosition({68.f, 194.f - i * 36.f});
            side->addChild(item);
        }

        // status box in the sidebar (fills the space under the tabs)
        mkPanel(m_mainLayer, {96.f, 46.f}, {68.f, 41.f}, {26, 4, 24});
        m_sideMode = mkLabel(m_mainLayer, "idle", "bigFont.fnt", 0.36f, {68.f, 52.f}, {0.5f, 0.5f}, white);
        m_sideSpeed = mkLabel(m_mainLayer, "1x speed", "chatFont.fnt", 0.7f, {68.f, 32.f}, {0.5f, 0.5f}, dim);

        for (int i = 0; i < kTabs; i++) {
            m_tabs[i] = CCNode::create();
            m_tabs[i]->setPosition({130.f, 16.f});
            m_tabs[i]->setContentSize({CW, CH});
            m_mainLayer->addChild(m_tabs[i]);
            m_menus[i] = CCMenu::create();
            m_menus[i]->setPosition({0, 0});
            m_menus[i]->setZOrder(10);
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
        ccColor3B dim{225, 175, 225}, white{255, 245, 255};
        auto t = m_tabs[0];
        auto menu = m_menus[0];

        mkPanel(t, {320.f, 30.f}, {CW / 2, 178.f}, {30, 5, 28});
        m_info = mkLabel(t, "No macro loaded", "bigFont.fnt", 0.42f, {16.f, 178.f}, {0, 0.5f}, white);

        mkBtn(menu, "Disable", cGrey, {58.f, 138.f}, 66, [] {
            gdbot::act::stop();
            gdbot::note("GDBot: stopped");
        }, 30.f);
        m_recSpr = mkBtn(menu, "Record", cMaroon, {168.f, 138.f}, 66, [this] {
            if (gdbot::act::record()) closeAndResume();
        }, 30.f);
        m_playSpr = mkBtn(menu, "Play", cPurple, {278.f, 138.f}, 66, [this] {
            if (gdbot::act::replay()) closeAndResume();
        }, 30.f);

        mkBtn(menu, "Continue", cGreen, {58.f, 98.f}, 66, [this] {
            if (gdbot::act::cont()) closeAndResume();
        }, 30.f);
        mkBtn(menu, "Save", cGrey, {168.f, 98.f}, 66, [] { gdbot::act::saveNow(); }, 30.f);
        mkBtn(menu, "Clear", cRed, {278.f, 98.f}, 66, [] { gdbot::act::clear(); }, 30.f);

        mkLabel(t, "NAME", "bigFont.fnt", 0.36f, {16.f, 62.f}, {0, 0.5f}, dim);
        m_nameInput = mkInput(0, 190.f, "macro name", {160.f, 62.f}, b.name,
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-",
            [](std::string const& s) {
                gdbot::Bot::get().name = s;
                (void)Mod::get()->setSettingValue<std::string>("macro-name", s);
            });
        mkLabel(t, ".gdbm", "chatFont.fnt", 0.75f, {262.f, 62.f}, {0, 0.5f}, dim);

        mkPanel(t, {320.f, 46.f}, {CW / 2, 26.f}, {30, 5, 28});
        mkLabel(t, "ACTIONS", "bigFont.fnt", 0.27f, {62.f, 38.f}, {0.5f, 0.5f}, dim);
        mkLabel(t, "FRAME", "bigFont.fnt", 0.27f, {168.f, 38.f}, {0.5f, 0.5f}, dim);
        mkLabel(t, "TPS", "bigFont.fnt", 0.27f, {274.f, 38.f}, {0.5f, 0.5f}, dim);
        m_actions = mkLabel(t, "0", "bigFont.fnt", 0.45f, {62.f, 18.f}, {0.5f, 0.5f}, white);
        m_frame = mkLabel(t, "0", "bigFont.fnt", 0.45f, {168.f, 18.f}, {0.5f, 0.5f}, white);
        m_tpsLbl = mkLabel(t, "240", "bigFont.fnt", 0.45f, {274.f, 18.f}, {0.5f, 0.5f}, white);
    }

    void buildMacros(gdbot::Bot& b) {
        auto menu = m_menus[1];
        mkPanel(m_tabs[1], {320.f, 36.f}, {CW / 2, 178.f}, {36, 6, 32});
        mkInput(1, 190.f, "Search", {108.f, 178.f}, "", nullptr, [this](std::string const& s) {
            m_search = s;
            m_page = 0;
            defer([this] { rebuildList(); });
        });
        mkBtn(menu, "Import", cGreen, {276.f, 178.f}, 64, [this] {
            Ref<BotPopup> self = this;
            gdbot::act::importMacro([self] { self->defer([self] { self->rebuildList(); }); });
        });
        m_listNode = CCNode::create();
        m_tabs[1]->addChild(m_listNode);
        rebuildList();
    }

    void rebuildList() {
        m_listNode->removeAllChildren();
        auto& b = gdbot::Bot::get();
        ccColor3B white{255, 245, 255}, dim{225, 175, 225};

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
        menu->setZOrder(10);
        m_listNode->addChild(menu);

        if (names.empty()) {
            mkLabel(m_listNode, m_search.empty() ? "No macros yet - record one or tap Import"
                                                  : "No macros match your search",
                "chatFont.fnt", 0.85f, {CW / 2, 96.f}, {0.5f, 0.5f}, dim);
        }
        for (int i = 0; i < kPerPage; i++) {
            size_t idx = (size_t)m_page * kPerPage + i;
            if (idx >= names.size()) break;
            std::string name = names[idx];
            float y = 136.f - i * 36.f;
            bool sel = name == m_selected || name == b.name;
            mkPanel(m_listNode, {320.f, 32.f}, {CW / 2, y}, sel ? ccColor3B{105, 25, 90} : ccColor3B{36, 6, 32});

            std::string detail = "unreadable file";
            if (auto bytes = b.readBytes(name)) {
                auto info = gdbot::Bot::peek(*bytes);
                if (info.ok) {
                    detail = fmt::format("level {}  |  {} TPS  |  {} inputs", info.levelID, fmtNum(info.tps), info.inputs);
                }
            }
            mkLabel(m_listNode, clip(name, 22), "bigFont.fnt", 0.4f, {16.f, y + 6.f}, {0, 0.5f}, white);
            mkLabel(m_listNode, detail, "chatFont.fnt", 0.6f, {16.f, y - 8.f}, {0, 0.5f}, dim);

            mkBtn(menu, "Load", cGreen, {222.f, y}, 30, [this, name] {
                m_selected = name;
                gdbot::act::loadNamed(name);
                m_nameInput->setString(name);
                defer([this] { rebuildList(); });
            }, 24.f);
            mkIconBtn(menu, "GJ_shareBtn_001.png", {276.f, y}, 0.5f, [name] {
                gdbot::act::exportMacro(name);
            });
            mkIconBtn(menu, "GJ_deleteBtn_001.png", {308.f, y}, 0.55f, [this, name] {
                // GD's own confirmation dialog
                Ref<BotPopup> self = this;
                geode::createQuickPopup("Delete macro", "Delete <cr>" + name + "</c>? This can't be undone.",
                    "Cancel", "Delete", [self, name](FLAlertLayer*, bool btn2) {
                        if (!btn2) return;
                        bool ok = gdbot::Bot::get().deleteMacro(name);
                        gdbot::note(ok ? "GDBot: deleted " + name : "GDBot: couldn't delete " + name,
                            ok ? NotificationIcon::Success : NotificationIcon::Error);
                        self->defer([self] { self->rebuildList(); });
                    });
            });
        }

        mkArrow(menu, true, {118.f, 14.f}, [this] { m_page--; defer([this] { rebuildList(); }); });
        mkArrow(menu, false, {218.f, 14.f}, [this] { m_page++; defer([this] { rebuildList(); }); });
        mkLabel(m_listNode, fmt::format("{}/{}", m_page + 1, pages), "bigFont.fnt", 0.38f,
            {168.f, 14.f}, {0.5f, 0.5f}, white);
        mkLabel(m_listNode, fmt::format("{} macro{}", names.size(), names.size() == 1 ? "" : "s"),
            "chatFont.fnt", 0.65f, {312.f, 14.f}, {1.f, 0.5f}, dim);
    }

    void buildHacks(gdbot::Bot& b) {
        ccColor3B dim{225, 175, 225};
        auto menu = m_menus[2];
        static constexpr float kTpsPresets[] = {240, 360, 480, 1000, 2000, 6000, 10000, 100000, 1000000, 5000000};
        constexpr int nPresets = sizeof(kTpsPresets) / sizeof(float);

        // Noclip
        mkRow(2, 176.f, "Noclip");
        mkToggle(2, kNoclip, {312.f, 176.f}, b.noclip);

        // TPS bypass
        mkRow(2, 144.f, "TPS Bypass");
        mkToggle(2, kTpsOn, {312.f, 144.f}, b.tpsOn);
        m_tpsInput = mkInput(2, 78.f, "240", {220.f, 144.f}, fmtNum(b.tps), "0123456789.",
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
        mkArrow(menu, true, {168.f, 144.f}, [cycleTps] { cycleTps(-1); });
        mkArrow(menu, false, {270.f, 144.f}, [cycleTps] { cycleTps(+1); });

        // Speedhack
        mkRow(2, 112.f, "Speedhack");
        m_speedInput = mkInput(2, 78.f, "1.0", {220.f, 112.f}, fmtNum(gdbot::g_speedVal.load()), "0123456789.",
            [](std::string const& s) {
                double v = std::strtod(s.c_str(), nullptr);
                if (v >= 0.05 && v <= 10.0) gdbot::setSpeed((float)v);
            });
        auto stepSpeed = [this](float d) {
            gdbot::setSpeed(std::round((gdbot::g_speedVal.load() + d) * 100.f) / 100.f);
            m_speedInput->setString(fmtNum(gdbot::g_speedVal.load()));
        };
        mkArrow(menu, true, {168.f, 112.f}, [stepSpeed] { stepSpeed(-0.1f); });
        mkArrow(menu, false, {270.f, 112.f}, [stepSpeed] { stepSpeed(+0.1f); });
        mkToggle(2, kSpeedOn, {312.f, 112.f}, gdbot::g_speedOn.load());

        // Autoclicker
        mkRow(2, 80.f, "Autoclicker");
        mkToggle(2, kAcOn, {312.f, 80.f}, b.acOn);

        mkPanel(m_tabs[2], {320.f, 28.f}, {CW / 2, 48.f}, {36, 6, 32});
        mkLabel(m_tabs[2], "Hold ms", "bigFont.fnt", 0.32f, {14.f, 48.f}, {0, 0.5f}, dim);
        mkInput(2, 62.f, "15", {104.f, 48.f}, fmtNum(b.acHoldMs), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.001 && v <= 100000.0) {
                gdbot::Bot::get().acHoldMs = v;
                Mod::get()->setSavedValue<double>("ac-hold-ms", v);
            }
        });
        mkLabel(m_tabs[2], "Release ms", "bigFont.fnt", 0.32f, {162.f, 48.f}, {0, 0.5f}, dim);
        mkInput(2, 62.f, "3", {276.f, 48.f}, fmtNum(b.acRelMs), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.001 && v <= 100000.0) {
                gdbot::Bot::get().acRelMs = v;
                Mod::get()->setSavedValue<double>("ac-rel-ms", v);
            }
        });

        mkRow(2, 16.f, "Only while holding");
        mkToggle(2, kAcHold, {312.f, 16.f}, b.acHold);
    }

    void buildSettings(gdbot::Bot& b) {
        ccColor3B dim{225, 175, 225};
        mkRow(3, 176.f, "Autosave macros");
        mkToggle(3, kAutosave, {312.f, 176.f}, b.autosave);
        mkRow(3, 144.f, "Replay correction");
        mkToggle(3, kCorrection, {312.f, 144.f}, b.correction);
        mkRow(3, 112.f, "Correction tolerance");
        mkInput(3, 70.f, "0.01", {282.f, 112.f}, fmtNum(b.tolerance), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.0 && v <= 5.0) {
                gdbot::Bot::get().tolerance = v;
                (void)Mod::get()->setSettingValue<double>("tolerance", v);
            }
        });
        mkRow(3, 80.f, "Show status text");
        mkToggle(3, kHud, {312.f, 80.f}, b.showStatus);

        mkLabel(m_tabs[3], "Macros are stored in the mod's save folder (macros/).", "chatFont.fnt", 0.65f,
            {CW / 2, 44.f}, {0.5f, 0.5f}, dim);
        mkLabel(m_tabs[3], "Use Import / Export in the Macros tab to move them around.", "chatFont.fnt", 0.65f,
            {CW / 2, 26.f}, {0.5f, 0.5f}, dim);
    }

    // ---- behaviour -----------------------------------------------------------------------
    void closeAndResume() {
        // close the popup, then resume the paused game so the run starts right away
        this->onClose(nullptr);
        gdbot::act::resumeGame();
    }

    void showTab(int i) {
        m_cur = i;
        char const* titles[kTabs] = {"Macro Controls", "Macro List", "Hacks", "Settings"};
        m_section->setString(titles[i]);
        for (int t = 0; t < kTabs; t++) {
            bool on = t == i;
            m_tabs[t]->setVisible(on);
            m_menus[t]->setEnabled(on);
            for (auto in : m_inputs[t]) in->setEnabled(on);
            m_tabBg[t]->setColor(on ? ccColor3B{20, 120, 75} : ccColor3B{75, 16, 64});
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
            case kSpeedOn:
                gdbot::g_speedOn = v;
                Mod::get()->setSavedValue<bool>("speed-on", v);
                gdbot::applySpeed();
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
                b.macro.frames.size() * b.macro.stride), 30).c_str());
        }
        m_actions->setString(fmt::format("{}", b.macro.presses() + b.macro.releases()).c_str());
        m_frame->setString(fmt::format("{}", pl ? (uint32_t)pl->m_gameState.m_currentProgress : 0u).c_str());
        m_tpsLbl->setString(fmtNum(b.effectiveTps()).c_str());

        m_sideMode->setString(state.empty() ? "idle" : state.c_str());
        m_sideMode->setColor(b.mode == gdbot::Mode::Record ? ccColor3B{255, 120, 120}
                           : b.mode == gdbot::Mode::Replay ? ccColor3B{150, 255, 160} : ccColor3B{255, 245, 255});
        m_sideSpeed->setString(fmt::format("{}x speed", fmtNum(gdbot::g_speed.load())).c_str());

        // active mode button at full colour, the others dimmed
        m_recSpr->setColor(b.mode == gdbot::Mode::Record ? cMaroon : scaled(cMaroon, 0.55f));
        m_playSpr->setColor(b.mode == gdbot::Mode::Replay ? cPurple : scaled(cPurple, 0.55f));

        // keep togglers in sync with real state (also reverts locked toggles)
        auto sync = [this](int key, bool v) {
            auto it = m_togglers.find(key);
            if (it != m_togglers.end() && it->second->isToggled() != v) it->second->toggle(v);
        };
        sync(kNoclip, b.noclip); sync(kSpeedOn, gdbot::g_speedOn.load()); sync(kTpsOn, b.tpsOn); sync(kAcOn, b.acOn); sync(kAcHold, b.acHold);
        sync(kAutosave, b.autosave); sync(kCorrection, b.correction); sync(kHud, b.showStatus);
    }
};
