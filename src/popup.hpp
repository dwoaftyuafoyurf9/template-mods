// GDBot menu -- ToastyReplay-style layout: smooth rounded panels, animated switches,
// a 2x2 tab grid in the top-right corner and swappable colour themes.
// Opened from the bottom-left "Bot" button of the pause menu.
#pragma once

#include "bot.hpp"
#include "ui.hpp"
#include "counter.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <algorithm>
#include <map>

class BotPopup : public geode::Popup {
public:
    enum Key { kNoclip = 1, kTpsOn, kAcOn, kAcHold, kAutosave, kCorrection, kHud, kSpeedOn, kStepper, kClickSteps, kFps };
    enum Page { PRecord = 0, PAssist, PMacros, PEditor, PSettings, PFrames };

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
    using RR = ui::RRect;
    struct BtnRef { RR* bg = nullptr; CCLabelBMFont* lbl = nullptr; };

    static constexpr float W = 500.f, H = 300.f;
    static constexpr float X0 = 118.f, CW = 372.f; // content area
    static constexpr int kPages = 6;
    static constexpr int kPerPage = 4;

    ui::Theme m_t = ui::themes()[0];
    int m_themeIdx = 0;
    bool m_ready = false;

    CCNode* m_ui = nullptr;
    CCNode* m_pages[kPages] = {};
    CCMenu* m_menus[kPages] = {};
    std::vector<geode::TextInput*> m_inputs[kPages];
    std::vector<std::pair<int, ui::SwitchNode*>> m_switches;
    int m_cur = 0;

    CCLabelBMFont* m_title = nullptr;
    CCLabelBMFont* m_actions = nullptr;
    CCLabelBMFont* m_frame = nullptr;
    CCLabelBMFont* m_tpsLbl = nullptr;
    BtnRef m_rec, m_play;
    geode::TextInput* m_nameInput = nullptr;

    // tab grid overlay
    CCNode* m_grid = nullptr;
    bool m_gridOpen = false;
    RR* m_tileBg[kPages] = {};
    CCLabelBMFont* m_tileTitle[kPages] = {};
    CCLabelBMFont* m_tileSub[kPages] = {};

    // macro list
    CCNode* m_listNode = nullptr;
    int m_listPage = 0;
    int m_macroCount = 0;
    std::string m_search;
    CCLabelBMFont* m_countLbl = nullptr;

    // frame counter
    CCNode* m_countNode = nullptr;
    int m_countPage = 0;
    BtnRef m_resBtn, m_modeBtn, m_cbfBtn, m_pathBtn;

    // macro editor
    CCNode* m_editNode = nullptr;
    std::vector<geode::TextInput*> m_editInputs;
    int m_editPage = 0;
    bool m_addDown = true;
    BtnRef m_addType;
    geode::TextInput* m_addFrame = nullptr;

    // ---- helpers ------------------------------------------------------------------------
    static std::string up(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::toupper(c); });
        return s;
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
    void defer(std::function<void()> fn) {
        Ref<BotPopup> self = this;
        Loader::get()->queueInMainThread([self, fn]() { fn(); });
    }

    RR* panel(CCNode* parent, CCPoint c, CCSize s, float r, ccColor3B col, float a = 1.f,
              ccColor3B border = {0, 0, 0}, float ba = 0.f) {
        auto p = RR::create(s, r, col, a, border, ba);
        p->setPosition(c);
        parent->addChild(p);
        return p;
    }

    void iconTile(CCNode* parent, CCPoint c, int icon) {
        panel(parent, c, {22.f, 22.f}, 7.f, m_t.tile);
        auto d = CCDrawNode::create();
        d->setPosition({c.x - 11.f, c.y - 11.f});
        ui::drawIcon(d, icon, m_t.accent, m_t.tile);
        parent->addChild(d);
    }

    // a labelled row bar: icon tile + uppercase label
    void rowBg(int page, CCPoint c, CCSize s, int icon, std::string const& text, float labelScale = 0.72f) {
        panel(m_pages[page], c, s, 11.f, m_t.row, 1.f, m_t.line, 1.f);
        iconTile(m_pages[page], {c.x - s.width / 2 + 18.f, c.y}, icon);
        ui::label(m_pages[page], up(text), "chatFont.fnt", labelScale,
            {c.x - s.width / 2 + 36.f, c.y}, {0, 0.5f}, m_t.text);
    }

    void section(int page, std::string const& text, float x, float y, float w) {
        auto d = CCDrawNode::create();
        d->drawDot(ccp(x + 3.f, y), 2.f, ui::f4(m_t.accent));
        m_pages[page]->addChild(d);
        auto l = ui::label(m_pages[page], up(text), "chatFont.fnt", 0.6f, {x + 11.f, y}, {0, 0.5f}, m_t.dim);
        float used = 11.f + l->getContentSize().width * 0.6f + 6.f;
        if (w - used > 4.f) ui::line(m_pages[page], ccp(x + used, y), ccp(x + w, y), 1.2f, m_t.line);
    }

    BtnRef textBtn(CCMenu* menu, CCPoint c, CCSize sz, std::string const& text, ccColor3B fill, ccColor3B tcol,
                   std::function<void()> fn, bool border = false, bool chevron = false, float scale = 0.7f) {
        auto holder = CCNode::create();
        holder->setContentSize(sz);
        auto bg = RR::create(sz, std::min(10.f, sz.height / 2), fill, 1.f, m_t.line, border ? 1.f : 0.f);
        bg->setPosition({sz.width / 2, sz.height / 2});
        holder->addChild(bg);
        auto lbl = ui::label(holder, text, "chatFont.fnt", scale,
            {sz.width / 2 - (chevron ? 4.f : 0.f), sz.height / 2}, {0.5f, 0.5f}, tcol);
        if (chevron) {
            auto d = CCDrawNode::create();
            float cx = sz.width - 9.f, cy = sz.height / 2;
            d->drawSegment(ccp(cx - 3.f, cy + 1.5f), ccp(cx, cy - 1.5f), 0.7f, ui::f4(tcol));
            d->drawSegment(ccp(cx, cy - 1.5f), ccp(cx + 3.f, cy + 1.5f), 0.7f, ui::f4(tcol));
            holder->addChild(d);
        }
        auto item = CCMenuItemExt::createSpriteExtra(holder, [fn](CCMenuItemSpriteExtra*) { fn(); });
        item->setPosition(c);
        menu->addChild(item);
        return {bg, lbl};
    }

    void switchAt(int page, int key, CCPoint pos, bool init) {
        auto sw = ui::SwitchNode::create(init, m_t);
        auto item = CCMenuItemExt::createSpriteExtra(sw, [this, sw, key](CCMenuItemSpriteExtra*) {
            bool v = !sw->isOn();
            sw->setOn(v, true);
            onSwitch(key, v);
        });
        item->setPosition(pos);
        m_menus[page]->addChild(item);
        m_switches.push_back({key, sw});
    }

    geode::TextInput* valueBox(int page, CCPoint pos, float w, std::string const& init, char const* filter,
                               std::function<void(std::string const&)> cb, char const* ph = "") {
        float s = 0.72f;
        auto in = geode::TextInput::create(w / s, ph, "chatFont.fnt");
        in->setScale(s);
        in->setPosition(pos);
        if (filter) in->setFilter(filter);
        in->setString(init);
        in->setCallback([this, cb](std::string const& v) { if (m_ready) cb(v); });
        in->setEnabled(false);
        m_pages[page]->addChild(in, 3);
        m_inputs[page].push_back(in);
        return in;
    }

    static bool stateOf(int key) {
        auto& b = gdbot::Bot::get();
        switch (key) {
            case kNoclip: return b.noclip;
            case kTpsOn: return b.tpsOn;
            case kSpeedOn: return gdbot::g_speedOn.load();
            case kAcOn: return b.acOn;
            case kAcHold: return b.acHold;
            case kAutosave: return b.autosave;
            case kCorrection: return b.correction;
            case kHud: return b.showStatus;
            case kStepper: return b.stepper;
            case kClickSteps: return b.clickSteps;
            case kFps: return b.fpsOn;
        }
        return false;
    }

    // ---- construction ------------------------------------------------------------------
    bool init() {
        if (!Popup::init(W, H)) return false;

        // hide Popup's default GD frame + close button, we draw our own window
        if (auto kids = m_mainLayer->getChildren()) {
            for (auto c : CCArrayExt<CCNode*>(kids)) c->setVisible(false);
        }
        if (m_closeBtn) m_closeBtn->setVisible(false);

        int saved = Mod::get()->getSavedValue<int>("theme", 0);
        m_themeIdx = std::clamp(saved, 0, (int)ui::themes().size() - 1);
        m_t = ui::themes()[m_themeIdx];

        buildAll();
        this->schedule(schedule_selector(BotPopup::refresh), 0.2f);
        return true;
    }

    void buildAll() {
        m_ready = false;
        if (m_ui) m_ui->removeFromParent();
        m_switches.clear();
        for (int i = 0; i < kPages; i++) m_inputs[i].clear();
        m_editInputs.clear();
        m_editNode = nullptr;
        m_listNode = nullptr;
        m_countNode = nullptr;
        m_gridOpen = false;

        m_ui = CCNode::create();
        m_ui->setContentSize({W, H});
        m_ui->setPosition({0, 0});
        m_mainLayer->addChild(m_ui, 5);

        // window + sidebar
        panel(m_ui, {W / 2, H / 2}, {W, H}, 24.f, m_t.window, 1.f, m_t.line, 1.f);
        panel(m_ui, {58.f, 150.f}, {96.f, 284.f}, 20.f, m_t.side, 1.f, m_t.line, 1.f);
        {
            auto band = CCDrawNode::create();
            CCPoint p[4] = {ccp(10.f, 112.f), ccp(106.f, 128.f), ccp(106.f, 190.f), ccp(10.f, 174.f)};
            band->drawPolygon(p, 4, ui::f4(m_t.accent, 0.12f), 0.5f, ui::f4(m_t.accent, 0.12f));
            m_ui->addChild(band, 1);

            // logo mark
            auto logo = CCNode::create();
            logo->setPosition({58.f, 246.f});
            m_ui->addChild(logo, 2);
            auto body = RR::create({38.f, 30.f}, 11.f, m_t.accent);
            logo->addChild(body);
            auto d = CCDrawNode::create();
            d->drawDot(ccp(-7.f, 3.f), 3.f, ui::f4(m_t.onAccent));
            d->drawDot(ccp(7.f, 3.f), 3.f, ui::f4(m_t.onAccent));
            d->drawSegment(ccp(-4.f, -6.f), ccp(4.f, -6.f), 0.9f, ui::f4(m_t.onAccent));
            d->drawSegment(ccp(0.f, 15.f), ccp(0.f, 21.f), 0.9f, ui::f4(m_t.accent));
            d->drawDot(ccp(0.f, 23.f), 2.4f, ui::f4(m_t.accent));
            logo->addChild(d);
        }

        // header: chevron (close), title, grid button, separator
        auto hdr = CCMenu::create();
        hdr->setPosition({0, 0});
        m_ui->addChild(hdr, 12);
        {
            auto h = CCNode::create();
            h->setContentSize({28.f, 28.f});
            auto bg = RR::create({28.f, 28.f}, 14.f, m_t.tile);
            bg->setPosition({14.f, 14.f});
            h->addChild(bg);
            auto d = CCDrawNode::create();
            d->drawSegment(ccp(10.f, 16.f), ccp(14.f, 12.f), 1.1f, ui::f4(m_t.accent));
            d->drawSegment(ccp(14.f, 12.f), ccp(18.f, 16.f), 1.1f, ui::f4(m_t.accent));
            h->addChild(d);
            auto item = CCMenuItemExt::createSpriteExtra(h, [this](CCMenuItemSpriteExtra*) { this->onClose(nullptr); });
            item->setPosition({X0 + 14.f, 270.f});
            hdr->addChild(item);

            auto g = CCNode::create();
            g->setContentSize({28.f, 28.f});
            auto gbg = RR::create({28.f, 28.f}, 14.f, m_t.tile);
            gbg->setPosition({14.f, 14.f});
            g->addChild(gbg);
            auto gd = CCDrawNode::create();
            for (int ix = 0; ix < 2; ix++) {
                for (int iy = 0; iy < 2; iy++) {
                    gd->drawDot(ccp(10.f + ix * 8.f, 10.f + iy * 8.f), 2.3f, ui::f4(m_t.accent));
                }
            }
            g->addChild(gd);
            auto gitem = CCMenuItemExt::createSpriteExtra(g, [this](CCMenuItemSpriteExtra*) { toggleGrid(); });
            gitem->setPosition({X0 + CW - 14.f, 270.f});
            hdr->addChild(gitem);
        }
        m_title = ui::label(m_ui, "RECORD", "bigFont.fnt", 0.5f, {X0 + 40.f, 270.f}, {0, 0.5f}, m_t.text);
        ui::line(m_ui, ccp(X0, 249.f), ccp(X0 + CW, 249.f), 1.4f, m_t.line);

        // pages
        for (int i = 0; i < kPages; i++) {
            m_pages[i] = CCNode::create();
            m_pages[i]->setContentSize({W, H});
            m_pages[i]->setAnchorPoint({0.5f, 0.5f});
            m_pages[i]->setPosition({W / 2, H / 2});
            m_pages[i]->setVisible(false);
            m_ui->addChild(m_pages[i], 2);
            m_menus[i] = CCMenu::create();
            m_menus[i]->setPosition({0, 0});
            m_menus[i]->setZOrder(10);
            m_pages[i]->addChild(m_menus[i]);
        }
        buildRecord();
        buildAssist();
        buildMacros();
        buildEditor();
        buildSettings();
        buildFrames();
        buildGrid();

        m_ready = true;
        showPage(m_cur, true);
        refresh(0.f);
    }

    // ---- RECORD page --------------------------------------------------------------------
    void buildRecord() {
        auto& b = gdbot::Bot::get();
        int P = PRecord;
        auto menu = m_menus[P];
        float lc = X0 + 91.f; // left column centre (w 182)
        float rc = 402.f;     // right column centre (w 176)

        section(P, "Record & Macro", X0, 236.f, 182.f);
        panel(m_pages[P], {lc, 212.f}, {182.f, 28.f}, 11.f, m_t.row, 1.f, m_t.line, 1.f);
        m_nameInput = valueBox(P, {X0 + 62.f, 212.f}, 112.f, b.name,
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-",
            [](std::string const& s) {
                gdbot::Bot::get().name = s;
                (void)Mod::get()->setSettingValue<std::string>("macro-name", s);
            }, "macro name");
        textBtn(menu, {270.f, 212.f}, {58.f, 18.f}, ".GDBM", m_t.tile, m_t.accent,
            [this] { showPage(PMacros, true); }, false, true, 0.62f);

        auto light = m_t.row;
        m_rec = textBtn(menu, {X0 + 29.f, 180.f}, {58.f, 28.f}, "RECORD", m_t.btn, m_t.text, [this] {
            if (gdbot::act::record()) closeAndResume();
        });
        m_play = textBtn(menu, {lc, 180.f}, {58.f, 28.f}, "REPLAY", m_t.btn, m_t.text, [this] {
            if (gdbot::act::replay()) closeAndResume();
        });
        textBtn(menu, {X0 + 153.f, 180.f}, {58.f, 28.f}, "CONTINUE", m_t.btn, m_t.text, [this] {
            if (gdbot::act::cont()) closeAndResume();
        }, false, false, 0.62f);

        textBtn(menu, {X0 + 29.f, 148.f}, {58.f, 28.f}, "SAVE", light, m_t.text, [] { gdbot::act::saveNow(); }, true);
        textBtn(menu, {lc, 148.f}, {58.f, 28.f}, "LOAD", light, m_t.text, [] {
            gdbot::act::loadNamed(gdbot::Bot::get().name);
        }, true);
        textBtn(menu, {X0 + 153.f, 148.f}, {58.f, 28.f}, "CLEAR", light, m_t.text, [] { gdbot::act::clear(); }, true);

        // stats strip
        panel(m_pages[P], {lc, 110.f}, {182.f, 40.f}, 12.f, m_t.row, 1.f, m_t.line, 1.f);
        ui::line(m_pages[P], ccp(X0 + 61.f, 99.f), ccp(X0 + 61.f, 121.f), 1.2f, m_t.line);
        ui::line(m_pages[P], ccp(X0 + 122.f, 99.f), ccp(X0 + 122.f, 121.f), 1.2f, m_t.line);
        float sx[3] = {X0 + 30.f, lc, X0 + 152.f};
        char const* caps[3] = {"ACTIONS", "FRAME", "TPS"};
        for (int i = 0; i < 3; i++) ui::label(m_pages[P], caps[i], "chatFont.fnt", 0.5f, {sx[i], 120.f}, {0.5f, 0.5f}, m_t.dim);
        m_actions = ui::label(m_pages[P], "0", "chatFont.fnt", 0.9f, {sx[0], 102.f}, {0.5f, 0.5f}, m_t.text);
        m_frame = ui::label(m_pages[P], "0", "chatFont.fnt", 0.9f, {sx[1], 102.f}, {0.5f, 0.5f}, m_t.text);
        m_tpsLbl = ui::label(m_pages[P], "240", "chatFont.fnt", 0.9f, {sx[2], 102.f}, {0.5f, 0.5f}, m_t.text);

        // physics
        section(P, "Physics", X0, 78.f, 182.f);
        rowBg(P, {lc, 54.f}, {182.f, 28.f}, ui::IGauge, "TPS (240+)", 0.64f);
        valueBox(P, {231.f, 54.f}, 46.f, fmtNum(b.tps), "0123456789.", [](std::string const& s) {
            auto& bb = gdbot::Bot::get();
            if (bb.mode != gdbot::Mode::Off) { gdbot::note("GDBot: TPS is locked while recording/replaying"); return; }
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 240.0 && v <= 5'000'000.0) { // below 240 the bypass can't apply it
                bb.tps = (float)v;
                Mod::get()->setSavedValue<double>("tps", v);
                bb.syncFps();
            }
        }, "240");
        switchAt(P, kTpsOn, {X0 + 182.f - 23.f, 54.f}, b.tpsOn);

        rowBg(P, {lc, 22.f}, {182.f, 28.f}, ui::IFast, "Speedhack", 0.64f);
        valueBox(P, {231.f, 22.f}, 46.f, fmtNum(gdbot::g_speedVal.load()), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.05 && v <= 10.0) gdbot::setSpeed((float)v);
        }, "1.0");
        switchAt(P, kSpeedOn, {X0 + 182.f - 23.f, 22.f}, gdbot::g_speedOn.load());

        // divider + quick access column
        ui::line(m_pages[P], ccp(307.f, 30.f), ccp(307.f, 230.f), 1.2f, m_t.line);
        section(P, "Quick Access", 314.f, 236.f, 176.f);
        struct Q { char const* name; int icon; int key; };
        Q rows[6] = {
            {"Noclip", ui::IGhost, kNoclip}, {"Autoclicker", ui::IClick, kAcOn},
            {"Hold To Click", ui::ICheck, kAcHold}, {"Frame Stepper", ui::IPlay, kStepper},
            {"Click On Steps", ui::IFrame, kClickSteps}, {"Status Text", ui::IBars, kHud},
        };
        for (int i = 0; i < 6; i++) {
            float y = 208.f - i * 32.f;
            rowBg(P, {rc, y}, {176.f, 28.f}, rows[i].icon, rows[i].name, 0.68f);
            switchAt(P, rows[i].key, {490.f - 23.f, y}, stateOf(rows[i].key));
        }
    }

    // ---- ASSIST page --------------------------------------------------------------------
    static char const* pathName() {
        int len = Mod::get()->getSavedValue<int>("traj-len", 0);
        return len >= 480 ? "LONG" : len >= 240 ? "MID" : len >= 120 ? "SHORT" : "OFF";
    }

    void buildAssist() {
        auto& b = gdbot::Bot::get();
        int P = PAssist;
        float c = X0 + CW / 2;
        section(P, "Bot Assist", X0, 236.f, CW);
        float y[8] = {214.f, 186.5f, 159.f, 131.5f, 104.f, 76.5f, 49.f, 21.5f};
        CCSize rs = {CW, 25.f};

        rowBg(P, {c, y[0]}, rs, ui::IClick, "Autoclicker");
        switchAt(P, kAcOn, {490.f - 23.f, y[0]}, b.acOn);

        rowBg(P, {c, y[1]}, rs, ui::IBars, "Click Hold (ms)");
        valueBox(P, {490.f - 38.f, y[1]}, 62.f, fmtNum(b.acHoldMs), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.001 && v <= 100000.0) {
                gdbot::Bot::get().acHoldMs = v;
                Mod::get()->setSavedValue<double>("ac-hold-ms", v);
            }
        }, "15");

        rowBg(P, {c, y[2]}, rs, ui::IBars, "Click Release (ms)");
        valueBox(P, {490.f - 38.f, y[2]}, 62.f, fmtNum(b.acRelMs), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.001 && v <= 100000.0) {
                gdbot::Bot::get().acRelMs = v;
                Mod::get()->setSavedValue<double>("ac-rel-ms", v);
            }
        }, "3");

        rowBg(P, {c, y[3]}, rs, ui::ICheck, "Only While Holding");
        switchAt(P, kAcHold, {490.f - 23.f, y[3]}, b.acHold);

        rowBg(P, {c, y[4]}, rs, ui::IGhost, "Noclip");
        switchAt(P, kNoclip, {490.f - 23.f, y[4]}, b.noclip);

        rowBg(P, {c, y[5]}, rs, ui::IPlay, "Frame Stepper");
        switchAt(P, kStepper, {490.f - 23.f, y[5]}, b.stepper);
        // how many frames << and >> move (shown on-screen while the stepper is on)
        ui::label(m_pages[P], "STEP", "chatFont.fnt", 0.6f, {490.f - 23.f - 17.f - 6.f - 46.f - 24.f, y[5]}, {1.f, 0.5f}, m_t.dim);
        valueBox(P, {490.f - 23.f - 17.f - 6.f - 23.f, y[5]}, 46.f, std::to_string(b.stepSize), "0123456789",
            [](std::string const& s) {
                int v = (int)std::strtol(s.c_str(), nullptr, 10);
                if (v >= 1 && v <= 1000) {
                    gdbot::Bot::get().stepSize = v;
                    Mod::get()->setSavedValue<int>("step-size", v);
                }
            }, "5");

        rowBg(P, {c, y[6]}, rs, ui::IFrame, "Click On Steps");
        switchAt(P, kClickSteps, {490.f - 23.f, y[6]}, b.clickSteps);

        rowBg(P, {c, y[7]}, rs, ui::IPlay, "Show Trajectory");
        m_pathBtn = textBtn(m_menus[P], {490.f - 40.f, y[7]}, {66.f, 20.f}, pathName(), m_t.btn, m_t.text, [this] {
            int len = Mod::get()->getSavedValue<int>("traj-len", 0);
            int next = len >= 480 ? 0 : len >= 240 ? 480 : len >= 120 ? 240 : 120;
            Mod::get()->setSavedValue<int>("traj-len", next);
            m_pathBtn.lbl->setString(pathName());
        }, false, false, 0.55f);
    }

    // ---- MACROS page --------------------------------------------------------------------
    void buildMacros() {
        int P = PMacros;
        section(P, "Macros", X0, 236.f, CW);
        panel(m_pages[P], {X0 + 128.f, 208.f}, {256.f, 28.f}, 11.f, m_t.row, 1.f, m_t.line, 1.f);
        valueBox(P, {X0 + 128.f, 208.f}, 236.f, "", nullptr, [this](std::string const& s) {
            m_search = s;
            m_listPage = 0;
            defer([this] { rebuildList(); });
        }, "Search macros");
        textBtn(m_menus[P], {X0 + CW - 47.f, 208.f}, {94.f, 28.f}, "IMPORT", m_t.accent, m_t.onAccent, [this] {
            Ref<BotPopup> self = this;
            gdbot::act::importMacro([self] { self->defer([self] { self->rebuildList(); }); });
        });
        m_listNode = CCNode::create();
        m_pages[P]->addChild(m_listNode, 1);
        rebuildList();
    }

    void rebuildList() {
        if (!m_listNode) return;
        m_listNode->removeAllChildren();
        auto& b = gdbot::Bot::get();

        std::vector<std::string> names;
        auto all = b.listMacros();
        m_macroCount = (int)all.size();
        for (auto const& n : all) {
            if (m_search.empty()) { names.push_back(n); continue; }
            std::string a = n, q = m_search;
            std::transform(a.begin(), a.end(), a.begin(), ::tolower);
            std::transform(q.begin(), q.end(), q.begin(), ::tolower);
            if (a.find(q) != std::string::npos) names.push_back(n);
        }
        int pages = std::max(1, (int)((names.size() + kPerPage - 1) / kPerPage));
        m_listPage = std::clamp(m_listPage, 0, pages - 1);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setZOrder(10);
        m_listNode->addChild(menu);

        float c = X0 + CW / 2;
        if (names.empty()) {
            ui::label(m_listNode, m_search.empty() ? "No macros yet - record one or import one"
                                                    : "No macros match your search",
                "chatFont.fnt", 0.8f, {c, 120.f}, {0.5f, 0.5f}, m_t.dim);
        }
        for (int i = 0; i < kPerPage; i++) {
            size_t idx = (size_t)m_listPage * kPerPage + i;
            if (idx >= names.size()) break;
            std::string name = names[idx];
            float y = 170.f - i * 36.f;
            bool cur = name == b.name;
            panel(m_listNode, {c, y}, {CW, 32.f}, 11.f, cur ? ui::mix(m_t.row, m_t.accent, 0.2f) : m_t.row,
                1.f, m_t.line, 1.f);
            iconTile(m_listNode, {X0 + 18.f, y}, ui::IBars);

            std::string detail = "unreadable file";
            if (auto bytes = b.readBytes(name)) {
                auto info = gdbot::Bot::peek(*bytes);
                if (info.ok) detail = fmt::format("level {}  |  {} TPS  |  {} inputs", info.levelID, fmtNum(info.tps), info.inputs);
            }
            ui::label(m_listNode, clip(name, 26), "chatFont.fnt", 0.85f, {X0 + 36.f, y + 6.f}, {0, 0.5f}, m_t.text);
            ui::label(m_listNode, detail, "chatFont.fnt", 0.55f, {X0 + 36.f, y - 8.f}, {0, 0.5f}, m_t.dim);

            textBtn(menu, {X0 + CW - 150.f, y}, {44.f, 22.f}, "LOAD", m_t.accent, m_t.onAccent, [this, name] {
                gdbot::act::loadNamed(name);
                if (m_nameInput) m_nameInput->setString(name);
                defer([this] { rebuildList(); });
            }, false, false, 0.62f);
            textBtn(menu, {X0 + CW - 98.f, y}, {54.f, 22.f}, "EXPORT", m_t.btn, m_t.text, [name] {
                gdbot::act::exportMacro(name);
            }, false, false, 0.62f);
            textBtn(menu, {X0 + CW - 44.f, y}, {34.f, 22.f}, "DEL", ccColor3B{196, 64, 64}, ccColor3B{255, 255, 255},
                [this, name] {
                    Ref<BotPopup> self = this;
                    geode::createQuickPopup("Delete macro", "Delete <cr>" + name + "</c>? This can't be undone.",
                        "Cancel", "Delete", [self, name](FLAlertLayer*, bool btn2) {
                            if (!btn2) return;
                            bool ok = gdbot::Bot::get().deleteMacro(name);
                            gdbot::note(ok ? "GDBot: deleted " + name : "GDBot: couldn't delete " + name,
                                ok ? NotificationIcon::Success : NotificationIcon::Error);
                            self->defer([self] { self->rebuildList(); });
                        });
                }, false, false, 0.58f);
        }

        // pager
        textBtn(menu, {X0 + CW - 100.f, 26.f}, {26.f, 22.f}, "<", m_t.row, m_t.text, [this] {
            m_listPage--;
            defer([this] { rebuildList(); });
        }, true);
        ui::label(m_listNode, fmt::format("{}/{}", m_listPage + 1, pages), "chatFont.fnt", 0.8f,
            {X0 + CW - 64.f, 26.f}, {0.5f, 0.5f}, m_t.text);
        textBtn(menu, {X0 + CW - 28.f, 26.f}, {26.f, 22.f}, ">", m_t.row, m_t.text, [this] {
            m_listPage++;
            defer([this] { rebuildList(); });
        }, true);
        m_countLbl = ui::label(m_listNode, fmt::format("{} macro{}", all.size(), all.size() == 1 ? "" : "s"),
            "chatFont.fnt", 0.7f, {X0 + 4.f, 26.f}, {0, 0.5f}, m_t.dim);

        // keep the new rows' menu inactive when this page is hidden
        menu->setEnabled(m_cur == PMacros && !m_gridOpen);
    }

    // ---- EDITOR page --------------------------------------------------------------------
    static constexpr int kEdPer = 4;

    void sortInputs() {
        auto& in = gdbot::Bot::get().macro.inputs;
        std::stable_sort(in.begin(), in.end(), [](gdbot::Input const& a, gdbot::Input const& b) {
            return a.frame != b.frame ? a.frame < b.frame : a.half < b.half;
        });
    }

    bool editAllowed() {
        if (gdbot::Bot::get().mode != gdbot::Mode::Off) {
            gdbot::note("GDBot: press Disable before editing the macro", NotificationIcon::Warning);
            return false;
        }
        return true;
    }

    void buildEditor() {
        int P = PEditor;
        float c = X0 + CW / 2;
        section(P, "Macro Editor", X0, 236.f, CW);

        // "add input" bar: frame number + click/release + ADD
        panel(m_pages[P], {c, 208.f}, {CW, 32.f}, 11.f, m_t.row, 1.f, m_t.line, 1.f);
        ui::label(m_pages[P], "ADD", "chatFont.fnt", 0.72f, {X0 + 14.f, 208.f}, {0, 0.5f}, m_t.text);
        m_addFrame = valueBox(P, {X0 + 90.f, 208.f}, 78.f, "0", "0123456789", [](std::string const&) {}, "frame");
        m_addType = textBtn(m_menus[P], {X0 + 200.f, 208.f}, {74.f, 22.f}, m_addDown ? "CLICK" : "RELEASE",
            m_t.btn, m_t.text, [this] {
                m_addDown = !m_addDown;
                m_addType.lbl->setString(m_addDown ? "CLICK" : "RELEASE");
            }, false, false, 0.62f);
        textBtn(m_menus[P], {X0 + CW - 44.f, 208.f}, {68.f, 22.f}, "ADD", m_t.accent, m_t.onAccent, [this] { addInput(); });

        m_editNode = CCNode::create();
        m_pages[P]->addChild(m_editNode, 1);
        rebuildEditor();
    }

    void addInput() {
        if (!editAllowed()) return;
        auto& b = gdbot::Bot::get();
        uint32_t f = (uint32_t)std::strtoul(m_addFrame->getString().c_str(), nullptr, 10);
        gdbot::Input in;
        in.frame = f;
        in.button = 1;
        in.down = m_addDown;
        in.p1 = true;
        if (b.macro.frames.empty() && b.macro.inputs.empty()) b.macro.levelID = b.levelID;
        b.macro.inputs.push_back(in);
        b.macro.flags |= gdbot::kFlagEdited;
        sortInputs();
        gdbot::note(fmt::format("GDBot: added a {} at frame {}", m_addDown ? "click" : "release", f), NotificationIcon::Success);
        defer([this] { rebuildEditor(); });
    }

    void rebuildEditor() {
        if (!m_editNode) return;
        m_editInputs.clear();
        m_editNode->removeAllChildren();
        auto& b = gdbot::Bot::get();
        auto& in = b.macro.inputs;
        float c = X0 + CW / 2;

        int pages = std::max(1, (int)((in.size() + kEdPer - 1) / kEdPer));
        m_editPage = std::clamp(m_editPage, 0, pages - 1);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setZOrder(10);
        m_editNode->addChild(menu);

        if (in.empty()) {
            ui::label(m_editNode, "No inputs - load or record a macro, or add one above", "chatFont.fnt", 0.8f,
                {c, 120.f}, {0.5f, 0.5f}, m_t.dim);
        }
        for (int k = 0; k < kEdPer; k++) {
            size_t idx = (size_t)m_editPage * kEdPer + k;
            if (idx >= in.size()) break;
            float y = 172.f - k * 34.f;
            auto const& it = in[idx];
            panel(m_editNode, {c, y}, {CW, 30.f}, 11.f, m_t.row, 1.f, m_t.line, 1.f);
            ui::label(m_editNode, fmt::format("#{}", idx + 1), "chatFont.fnt", 0.65f, {X0 + 12.f, y}, {0, 0.5f}, m_t.dim);

            // editable frame number (changes apply immediately; the list re-sorts on paging / save)
            float s = 0.72f;
            auto fin = geode::TextInput::create(78.f / s, "frame", "chatFont.fnt");
            fin->setScale(s);
            fin->setPosition({X0 + 92.f, y});
            fin->setFilter("0123456789");
            fin->setString(std::to_string(it.frame));
            fin->setCallback([this, idx](std::string const& v) {
                auto& bb = gdbot::Bot::get();
                if (v.empty() || idx >= bb.macro.inputs.size() || bb.mode != gdbot::Mode::Off) return;
                bb.macro.inputs[idx].frame = (uint32_t)std::strtoul(v.c_str(), nullptr, 10);
                bb.macro.flags |= gdbot::kFlagEdited;
            });
            m_editNode->addChild(fin, 3);
            m_editInputs.push_back(fin);

            // click <-> release
            textBtn(menu, {X0 + 202.f, y}, {74.f, 22.f}, it.down ? "CLICK" : "RELEASE",
                it.down ? m_t.accent : m_t.btn, it.down ? m_t.onAccent : m_t.text, [this, idx] {
                    if (!editAllowed()) return;
                    auto& bb = gdbot::Bot::get();
                    if (idx < bb.macro.inputs.size()) {
                        bb.macro.inputs[idx].down = !bb.macro.inputs[idx].down;
                        bb.macro.flags |= gdbot::kFlagEdited;
                    }
                    defer([this] { rebuildEditor(); });
                }, false, false, 0.62f);
            ui::label(m_editNode, it.p1 ? "P1" : "P2", "chatFont.fnt", 0.7f, {X0 + 262.f, y}, {0.5f, 0.5f}, m_t.dim);

            textBtn(menu, {X0 + CW - 34.f, y}, {44.f, 22.f}, "DEL", ccColor3B{196, 64, 64}, ccColor3B{255, 255, 255},
                [this, idx] {
                    if (!editAllowed()) return;
                    auto& bb = gdbot::Bot::get();
                    if (idx < bb.macro.inputs.size()) {
                        bb.macro.inputs.erase(bb.macro.inputs.begin() + idx);
                        bb.macro.flags |= gdbot::kFlagEdited;
                    }
                    defer([this] { rebuildEditor(); });
                }, false, false, 0.62f);
        }

        // footer: save, count, pager
        textBtn(menu, {X0 + 36.f, 34.f}, {64.f, 22.f}, "SAVE", m_t.accent, m_t.onAccent, [this] {
            if (!editAllowed()) return;
            sortInputs();
            gdbot::act::saveNow();
            defer([this] { rebuildEditor(); });
        });
        ui::label(m_editNode, fmt::format("{} inputs", in.size()), "chatFont.fnt", 0.7f, {X0 + 84.f, 34.f}, {0, 0.5f}, m_t.dim);
        textBtn(menu, {X0 + CW - 100.f, 34.f}, {26.f, 22.f}, "<", m_t.row, m_t.text, [this] {
            if (gdbot::Bot::get().mode == gdbot::Mode::Off) sortInputs();
            m_editPage--;
            defer([this] { rebuildEditor(); });
        }, true);
        ui::label(m_editNode, fmt::format("{}/{}", m_editPage + 1, pages), "chatFont.fnt", 0.8f,
            {X0 + CW - 64.f, 34.f}, {0.5f, 0.5f}, m_t.text);
        textBtn(menu, {X0 + CW - 28.f, 34.f}, {26.f, 22.f}, ">", m_t.row, m_t.text, [this] {
            if (gdbot::Bot::get().mode == gdbot::Mode::Off) sortInputs();
            m_editPage++;
            defer([this] { rebuildEditor(); });
        }, true);

        menu->setEnabled(m_cur == PEditor && !m_gridOpen);
        for (auto fi : m_editInputs) fi->setEnabled(m_cur == PEditor && !m_gridOpen);
    }

    // ---- SETTINGS page ------------------------------------------------------------------
    void buildSettings() {
        auto& b = gdbot::Bot::get();
        int P = PSettings;
        float c = X0 + CW / 2;
        section(P, "Appearance", X0, 236.f, CW);

        rowBg(P, {c, 210.f}, {CW, 30.f}, ui::IRing, "Theme");
        auto& themes = ui::themes();
        for (int i = 0; i < (int)themes.size(); i++) {
            float x = 490.f - 16.f - 25.f * (int)(themes.size() - 1 - i);
            bool sel = i == m_themeIdx;
            auto holder = CCNode::create();
            holder->setContentSize({24.f, 24.f});
            if (sel) {
                auto ring = RR::create({24.f, 24.f}, 12.f, m_t.text);
                ring->setPosition({12.f, 12.f});
                holder->addChild(ring);
            }
            auto dot = RR::create({18.f, 18.f}, 9.f, themes[i].accent);
            dot->setPosition({12.f, 12.f});
            holder->addChild(dot);
            auto item = CCMenuItemExt::createSpriteExtra(holder, [this, i](CCMenuItemSpriteExtra*) { applyTheme(i); });
            item->setPosition({x, 210.f});
            m_menus[P]->addChild(item);
        }

        section(P, "Behaviour", X0, 184.f, CW);
        CCSize rs = {CW, 28.f};
        rowBg(P, {c, 160.f}, rs, ui::IFrame, "Autosave Macros");
        switchAt(P, kAutosave, {490.f - 23.f, 160.f}, b.autosave);
        rowBg(P, {c, 128.f}, rs, ui::IRing, "Replay Correction");
        switchAt(P, kCorrection, {490.f - 23.f, 128.f}, b.correction);
        rowBg(P, {c, 96.f}, rs, ui::IGauge, "Correction Tolerance");
        valueBox(P, {490.f - 38.f, 96.f}, 62.f, fmtNum(b.tolerance), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 0.0 && v <= 5.0) {
                gdbot::Bot::get().tolerance = v;
                (void)Mod::get()->setSettingValue<double>("tolerance", v);
            }
        }, "0.01");
        rowBg(P, {c, 64.f}, rs, ui::IBars, "Status Text");
        switchAt(P, kHud, {490.f - 23.f, 64.f}, b.showStatus);

        // FPS Bypass (screen refresh rate; ported from Eclipse Menu's FPSBypass.cpp)
        rowBg(P, {c, 32.f}, rs, ui::IFast, "FPS Bypass");
        valueBox(P, {490.f - 23.f - 17.f - 6.f - 30.f, 32.f}, 60.f, fmtNum(b.fps), "0123456789.", [](std::string const& s) {
            double v = std::strtod(s.c_str(), nullptr);
            if (v >= 1.0 && v <= 100000.0) {
                auto& bb = gdbot::Bot::get();
                bb.fps = (float)v;
                Mod::get()->setSavedValue<double>("fps", v);
                if (bb.fpsOn) bb.applyFps();
            }
        }, "60");
        switchAt(P, kFps, {490.f - 23.f, 32.f}, b.fpsOn);
    }

    void applyTheme(int i) {
        if (i == m_themeIdx) return;
        m_themeIdx = i;
        m_t = ui::themes()[i];
        Mod::get()->setSavedValue<int>("theme", i);
        defer([this] { buildAll(); }); // rebuild next frame (we're inside a button callback)
    }

    // ---- FRAMES page (frame window counter) ----------------------------------------------
    static std::string resText() {
        return fmt::format("{} TPS", gdbot::count::setting("count-res", 240000));
    }
    static char const* modeText() {
        return gdbot::count::setting("count-exact", 1) ? "EXACT" : "FAST";
    }

    void countBox(float x, char const* caption, char const* key, int def) {
        ui::label(m_pages[PFrames], caption, "chatFont.fnt", 0.55f, {x, 180.f}, {0, 0.5f}, m_t.dim);
        valueBox(PFrames, {x + 62.f, 180.f}, 44.f, std::to_string(gdbot::count::setting(key, def)), "0123456789",
            [key](std::string const& v) {
                if (!v.empty()) gdbot::count::setSetting(key, (int)std::min(1'000'000L, std::strtol(v.c_str(), nullptr, 10)));
            });
    }

    void buildFrames() {
        int P = PFrames;
        section(P, "Frame Counter", X0, 236.f, CW);
        m_resBtn = textBtn(m_menus[P], {X0 + 62.f, 212.f}, {124.f, 26.f}, resText(), m_t.btn, m_t.text, [this] {
            int r = gdbot::count::setting("count-res", 240000);
            gdbot::count::setSetting("count-res", r >= 240000 ? 240 : r * 10);
            m_resBtn.lbl->setString(resText().c_str());
        });
        m_modeBtn = textBtn(m_menus[P], {X0 + 182.f, 212.f}, {100.f, 26.f}, modeText(), m_t.btn, m_t.text, [this] {
            gdbot::count::setSetting("count-exact", gdbot::count::setting("count-exact", 1) ? 0 : 1);
            m_modeBtn.lbl->setString(modeText());
        });
        textBtn(m_menus[P], {X0 + CW - 62.f, 212.f}, {124.f, 26.f}, gdbot::count::active() ? "STOP" : "COUNT",
            m_t.accent, m_t.onAccent, [this] {
                if (gdbot::count::active()) {
                    gdbot::count::stop();
                    defer([this] { buildAll(); });
                }
                else if (gdbot::count::start()) closeAndResume();
            });
        countBox(X0 + 2.f, "FROM #", "count-from", 1);
        countBox(X0 + 96.f, "TO # (0=all)", "count-to", 0);
        countBox(X0 + 190.f, "CHECK TICKS", "count-ahead", 240);
        countBox(X0 + 284.f, "WORK MS", "count-work", 12);

        m_countNode = CCNode::create();
        m_pages[P]->addChild(m_countNode, 1);
        rebuildCount();
    }

    void rebuildCount() {
        if (!m_countNode) return;
        m_countNode->removeAllChildren();
        auto const& rows = gdbot::count::rows;
        float c = X0 + CW / 2;

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setZOrder(10);
        m_countNode->addChild(menu);

        ui::label(m_countNode, clip(gdbot::count::message, 62), "chatFont.fnt", 0.6f, {X0 + 4.f, 157.f},
            {0, 0.5f}, m_t.dim);

        int pages = std::max(1, (int)((rows.size() + 3) / 4));
        m_countPage = std::clamp(m_countPage, 0, pages - 1);
        for (int k = 0; k < 4; k++) {
            size_t idx = (size_t)m_countPage * 4 + k;
            if (idx >= rows.size()) break;
            auto const& r = rows[idx];
            float y = 134.f - k * 27.f;
            panel(m_countNode, {c, y}, {CW, 25.f}, 10.f, m_t.row, 1.f, m_t.line, 1.f);
            ui::label(m_countNode, fmt::format("#{} {} P{} @{}", r.number, r.down ? "CLICK" : "RELEASE",
                r.p1 ? 1 : 2, r.frame), "chatFont.fnt", 0.6f, {X0 + 10.f, y}, {0, 0.5f}, m_t.dim);
            auto big = r.needed ? gdbot::count::shownText(r.window) + "f" : std::string("not needed");
            ui::label(m_countNode, big, "chatFont.fnt", 0.85f, {X0 + 178.f, y}, {0.5f, 0.5f}, m_t.accent);
            if (r.needed) {
                ui::label(m_countNode, fmt::format("{:.3f}  -{:.2f} +{:.2f}{}", r.window, r.early, r.late,
                    r.capped ? " limit" : ""), "chatFont.fnt", 0.6f, {X0 + CW - 10.f, y}, {1.f, 0.5f}, m_t.text);
            }
        }

        textBtn(menu, {X0 + 36.f, 24.f}, {70.f, 22.f}, "COPY CSV", m_t.btn, m_t.text, [] {
            if (gdbot::count::rows.empty()) return;
            geode::utils::clipboard::write(gdbot::count::csv());
            gdbot::note("GDBot: results copied", NotificationIcon::Success);
        }, false, false, 0.58f);
        m_cbfBtn = textBtn(menu, {X0 + 130.f, 24.f}, {96.f, 22.f},
            gdbot::count::cbfFrames() ? "CBF: ON" : "CBF: OFF", m_t.btn, m_t.text, [this] {
                gdbot::count::setSetting("count-cbf", gdbot::count::cbfFrames() ? 0 : 1);
                defer([this] { rebuildCount(); });
            }, false, false, 0.58f);
        textBtn(menu, {X0 + CW - 100.f, 24.f}, {26.f, 22.f}, "<", m_t.row, m_t.text, [this] {
            m_countPage--;
            defer([this] { rebuildCount(); });
        }, true);
        ui::label(m_countNode, fmt::format("{}/{}", m_countPage + 1, pages), "chatFont.fnt", 0.8f,
            {X0 + CW - 64.f, 24.f}, {0.5f, 0.5f}, m_t.text);
        textBtn(menu, {X0 + CW - 28.f, 24.f}, {26.f, 22.f}, ">", m_t.row, m_t.text, [this] {
            m_countPage++;
            defer([this] { rebuildCount(); });
        }, true);

        menu->setEnabled(m_cur == PFrames && !m_gridOpen);
    }

    // ---- tab grid (top-right) -----------------------------------------------------------
    void buildGrid() {
        m_grid = CCNode::create();
        m_grid->setContentSize({214.f, 210.f});
        m_grid->setAnchorPoint({1.f, 1.f});
        m_grid->setPosition({490.f, 254.f});
        m_grid->setVisible(false);
        m_ui->addChild(m_grid, 20);

        panel(m_grid, {107.f, 105.f}, {214.f, 210.f}, 18.f, m_t.side, 1.f, m_t.line, 1.f);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_grid->addChild(menu, 5);

        char const* names[kPages] = {"Record", "Assist", "Macros", "Editor", "Settings", "Frames"};
        int icons[kPages] = {ui::IRing, ui::IClick, ui::IBars, ui::IFrame, ui::IGauge, ui::ICheck};
        CCPoint pos[kPages] = {{55.f, 173.f}, {159.f, 173.f}, {55.f, 105.f}, {159.f, 105.f}, {55.f, 37.f}, {159.f, 37.f}};
        for (int i = 0; i < kPages; i++) {
            auto holder = CCNode::create();
            holder->setContentSize({98.f, 62.f});
            m_tileBg[i] = RR::create({98.f, 62.f}, 13.f, m_t.row, 1.f, m_t.line, 1.f);
            m_tileBg[i]->setPosition({49.f, 31.f});
            holder->addChild(m_tileBg[i]);
            auto d = CCDrawNode::create();
            d->setPosition({8.f, 32.f});
            ui::drawIcon(d, icons[i], m_t.accent, m_t.row);
            holder->addChild(d);
            m_tileTitle[i] = ui::label(holder, names[i], "chatFont.fnt", 0.9f, {11.f, 22.f}, {0, 0.5f}, m_t.text);
            m_tileSub[i] = ui::label(holder, "", "chatFont.fnt", 0.55f, {11.f, 9.f}, {0, 0.5f}, m_t.dim);
            auto item = CCMenuItemExt::createSpriteExtra(holder, [this, i](CCMenuItemSpriteExtra*) { showPage(i, true); });
            item->setPosition(pos[i]);
            menu->addChild(item);
        }
    }

    void setPagesEnabled(bool grid) {
        for (int p = 0; p < kPages; p++) {
            bool on = p == m_cur && !grid;
            m_menus[p]->setEnabled(on);
            for (auto in : m_inputs[p]) in->setEnabled(on);
        }
        if (m_listNode && m_listNode->getChildrenCount() > 0) {
            if (auto m = typeinfo_cast<CCMenu*>(m_listNode->getChildren()->objectAtIndex(0))) {
                m->setEnabled(m_cur == PMacros && !grid);
            }
        }
        if (m_editNode && m_editNode->getChildrenCount() > 0) {
            if (auto m = typeinfo_cast<CCMenu*>(m_editNode->getChildren()->objectAtIndex(0))) {
                m->setEnabled(m_cur == PEditor && !grid);
            }
        }
        for (auto in : m_editInputs) in->setEnabled(m_cur == PEditor && !grid);
        if (m_countNode && m_countNode->getChildrenCount() > 0) {
            if (auto m = typeinfo_cast<CCMenu*>(m_countNode->getChildren()->objectAtIndex(0))) {
                m->setEnabled(m_cur == PFrames && !grid);
            }
        }
    }

    void toggleGrid() {
        m_gridOpen = !m_gridOpen;
        m_grid->stopAllActions();
        if (m_gridOpen) {
            m_grid->setVisible(true);
            m_grid->setScale(0.8f);
            m_grid->runAction(CCEaseBackOut::create(CCScaleTo::create(0.2f, 1.f)));
        }
        else m_grid->setVisible(false);
        setPagesEnabled(m_gridOpen);
    }

    // ---- behaviour -----------------------------------------------------------------------
    void showPage(int i, bool animate) {
        m_cur = i;
        m_gridOpen = false;
        if (m_grid) m_grid->setVisible(false);
        char const* titles[kPages] = {"RECORD", "ASSIST", "MACROS", "EDITOR", "SETTINGS", "FRAMES"};
        m_title->setString(titles[i]);
        for (int p = 0; p < kPages; p++) m_pages[p]->setVisible(p == i);
        if (i == PEditor) rebuildEditor(); // pick up a freshly loaded / recorded macro
        if (i == PFrames) rebuildCount();
        setPagesEnabled(false);

        for (int p = 0; p < kPages; p++) {
            bool active = p == i;
            if (m_tileBg[p]) {
                m_tileBg[p]->recolor(active ? m_t.accent : m_t.row);
                m_tileTitle[p]->setColor(active ? m_t.onAccent : m_t.text);
                m_tileSub[p]->setColor(active ? m_t.onAccent : m_t.dim);
            }
        }
        if (animate) {
            auto root = m_pages[i];
            root->stopAllActions();
            root->setScale(0.97f);
            root->setPosition({W / 2 + 18.f, H / 2});
            root->runAction(CCSpawn::create(
                CCEaseExponentialOut::create(CCMoveTo::create(0.24f, ccp(W / 2, H / 2))),
                CCEaseExponentialOut::create(CCScaleTo::create(0.24f, 1.f)), nullptr));
        }
    }

    void closeAndResume() {
        // close the menu, then resume the paused game so the run starts right away
        this->onClose(nullptr);
        gdbot::act::resumeGame();
    }

    void onSwitch(int key, bool v) {
        auto& b = gdbot::Bot::get();
        switch (key) {
            case kNoclip: gdbot::act::setNoclip(v); break;
            case kTpsOn:
                if (b.mode != gdbot::Mode::Off) { gdbot::note("GDBot: TPS is locked while recording/replaying"); break; }
                b.tpsOn = v;
                Mod::get()->setSavedValue<bool>("tps-on", v);
                b.syncFps();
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
            case kStepper:
                b.stepper = v;
                b.stepReq = 0;
                if (!v) b.snaps.clear();
                else gdbot::note("GDBot: frame stepper on - use the << < > >> buttons in the level");
                break;
            case kClickSteps:
                b.clickSteps = v;
                Mod::get()->setSavedValue<bool>("click-steps", v);
                break;
            case kFps:
                b.fpsOn = v;
                Mod::get()->setSavedValue<bool>("fps-on", v);
                b.applyFps();
                break;
            case kHud:
                b.showStatus = v;
                (void)Mod::get()->setSettingValue<bool>("show-status", v);
                break;
        }
    }

    void refresh(float) {
        if (!m_ready) return;
        auto& b = gdbot::Bot::get();
        auto pl = PlayLayer::get();

        m_actions->setString(fmt::format("{}", b.macro.presses() + b.macro.releases()).c_str());
        m_frame->setString(fmt::format("{}", pl ? (uint32_t)pl->m_gameState.m_currentProgress : 0u).c_str());
        m_tpsLbl->setString(fmtNum(b.effectiveTps()).c_str());

        // active mode buttons light up in the accent colour
        bool rec = b.mode == gdbot::Mode::Record, play = b.mode == gdbot::Mode::Replay;
        m_rec.bg->recolor(rec ? m_t.accent : m_t.btn);
        m_rec.lbl->setColor(rec ? m_t.onAccent : m_t.text);
        m_play.bg->recolor(play ? m_t.accent : m_t.btn);
        m_play.lbl->setColor(play ? m_t.onAccent : m_t.text);

        // tab grid subtitles
        int assistOn = (b.acOn ? 1 : 0) + (b.noclip ? 1 : 0) + (b.stepper ? 1 : 0) + (b.clickSteps ? 1 : 0);
        m_tileSub[PRecord]->setString(rec ? "Recording" : play ? "Replaying" : "Idle");
        m_tileSub[PAssist]->setString(assistOn ? fmt::format("{} on", assistOn).c_str() : "All off");
        m_tileSub[PMacros]->setString(fmt::format("{} saved", m_macroCount).c_str());
        m_tileSub[PEditor]->setString(fmt::format("{} inputs", b.macro.inputs.size()).c_str());

        m_tileSub[PFrames]->setString(gdbot::count::active() ? "Counting"
            : fmt::format("{} results", gdbot::count::rows.size()).c_str());

        // keep every switch in sync with the real state (also reverts locked toggles)
        for (auto& [key, sw] : m_switches) {
            bool v = stateOf(key);
            if (sw->isOn() != v) sw->setOn(v, true);
        }
    }
};
