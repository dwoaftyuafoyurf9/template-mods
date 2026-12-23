#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

using namespace geode::prelude;

// 240 ticks/s x 1000 = 240,000 subticks/s. 1 subtick = 0.001 frame.
constexpr int SUB = 1000;

struct Input { int pos; bool down; int button; bool p1; };
struct Edge { int ok = 0; int fail = -1; int limit = 0; };
enum class Phase { Idle, Arm, Record, Stopped, Baseline, Search };

struct State {
    Phase phase = Phase::Idle;
    std::vector<Input> rec, run;
    std::vector<std::string> rows;
    std::vector<std::pair<double, std::string>> tight;
    size_t next = 0, index = 0;
    int tick = 0, end = 0, goal = 0, offset = 0, side = 0;
    int lookahead = 120;
    int unit = 1;               // subticks per search step
    std::vector<std::string> lines;
    bool exact = false, dead = false, own = false, inCommands = false;
    Edge edge[2];   // 0 = earlier, 1 = later
} g;

static std::string lastText = "No results yet.";
static std::string lastCsv;
static std::vector<std::string> lastLines;

static bool analyzing() { return g.phase == Phase::Baseline || g.phase == Phase::Search; }
static int tickOf(int pos) { return pos / SUB + 1; }

static void send(GJBaseGameLayer* layer, bool down, int button, bool p1) {
    g.own = true;
    layer->handleButton(down, button, p1);
    g.own = false;
}

static void status(std::string const& text) {
    auto pl = PlayLayer::get();
    if (!pl) return;
    auto label = static_cast<CCLabelBMFont*>(pl->getChildByID("status"_spr));
    if (!label) {
        label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setID("status"_spr);
        label->setScale(0.3f);
        label->setAnchorPoint({0.f, 1.f});
        auto size = CCDirector::get()->getWinSize();
        label->setPosition({10.f, size.height - 10.f});
        pl->addChild(label, 1000);
    }
    label->setString(text.c_str());
}

static void restart(PlayLayer* pl) {
    g.own = true;          // let the game's own reset inputs through
    pl->resetLevel();      // practice mode reloads our checkpoint
    g.own = false;
    send(pl, false, 1, true);
    send(pl, false, 1, false);
    g.tick = 0;
    g.next = 0;
    g.dead = false;
}

static void close(PlayLayer* pl, std::string const& message) {
    if (g.phase != Phase::Arm) {
        restart(pl);
        pl->removeCheckpoint(false);
    }
    g = State{};
    status(message);
}

static void report(PlayLayer* pl) {
    std::string csv = "input,type,time_frames,window_frames,window_ms,early,late,limit_hit,tps\n";
    for (auto const& row : g.rows) csv += fmt::format("{},{}\n", row, 240000 / g.unit);
    lastLines = g.lines;

    auto path = Mod::get()->getSaveDir() / "windows.csv";
    auto saved = geode::utils::file::writeString(path, csv);
    if (saved.isErr()) log::warn("Could not save the CSV");
    geode::utils::clipboard::write(csv);
    lastCsv = csv;

    std::sort(g.tight.begin(), g.tight.end());
    std::string text = g.tight.empty()
        ? "No valid windows. Turn off noclip and TPS bypass."
        : "Tightest inputs (240Hz frames):";
    for (size_t i = 0; i < std::min<size_t>(8, g.tight.size()); i++)
        text += "\n" + g.tight[i].second;
    lastText = text;
    close(pl, text);
}

static void startTrial(PlayLayer* pl) {
    g.run = g.rec;
    if (g.phase == Phase::Search) {
        if (g.side < 0) {
            // control test: remove this input (and a press's release)
            auto in = g.rec[g.index];
            g.run.erase(g.run.begin() + g.index);
            if (in.down && g.index < g.run.size() && !g.run[g.index].down &&
                g.run[g.index].button == in.button && g.run[g.index].p1 == in.p1)
                g.run.erase(g.run.begin() + g.index);
        } else {
            g.run[g.index].pos += (g.side == 0 ? -g.offset : g.offset) * g.unit;
        }
        status(fmt::format("{}%  Input {}/{}  {}  {:.3f}",
            g.index * 100 / g.rec.size(), g.index + 1, g.rec.size(),
            g.side < 0 ? "checking" : g.side == 0 ? "earlier" : "later",
            g.side < 0 ? 0.0 : g.offset * g.unit / 1000.0));
    }
    restart(pl);
}

// Set the limits for the current input, then run its control test.
static void beginInput(PlayLayer* pl) {
    int pos = g.rec[g.index].pos;
    g.goal = std::min(g.end, tickOf(pos) + g.lookahead);
    int lo = g.index > 0 ? g.rec[g.index - 1].pos : 0;
    int hi = g.goal * SUB - 1;
    if (g.index + 1 < g.rec.size()) hi = std::min(hi, g.rec[g.index + 1].pos);
    g.edge[0] = {0, -1, std::max(0, pos - lo) / g.unit};
    g.edge[1] = {0, -1, std::max(0, hi - pos) / g.unit};
    g.side = -1;
    startTrial(pl);
}

static void nextInput(PlayLayer* pl) {
    if (++g.index >= g.rec.size()) return report(pl);
    beginInput(pl);
}

// nearest whole 240Hz frame, never below 1
static long rounded(double window) { return std::max(1L, std::lround(window)); }

static char const* typeOf(Input const& in) { return in.down ? "press" : "release"; }

// Pick the next offset to test. Saves the row when both edges are known.
static void advance(PlayLayer* pl) {
    while (g.side < 2) {
        auto& e = g.edge[g.side];
        bool done = e.ok >= e.limit || (e.fail >= 0 && e.fail - e.ok <= 1);
        if (!done) {
            if (g.exact) g.offset = e.ok + 1;
            else if (e.fail < 0) g.offset = std::min(e.limit, std::max(1, e.ok * 2));
            else g.offset = (e.ok + e.fail) / 2;
            return startTrial(pl);
        }
        g.side++;
    }

    auto const& in = g.rec[g.index];
    auto const& early = g.edge[0];
    auto const& late = g.edge[1];
    double window = (early.ok + late.ok + 1) * g.unit / 1000.0;
    bool capped = early.fail < 0 || late.fail < 0;

    g.rows.push_back(fmt::format("{},{},{:.3f},{:.3f},{:.4f},{:.3f},{:.3f},{}",
        g.index + 1, typeOf(in), in.pos / 1000.0, window, window / 0.24,
        early.ok * g.unit / 1000.0, late.ok * g.unit / 1000.0, capped ? "yes" : "no"));
    g.tight.push_back({window, fmt::format("#{} {} @{}: {}f ({:.3f}){}",
        g.index + 1, typeOf(in), tickOf(in.pos), rounded(window), window, capped ? " (hit limit)" : "")});
    g.lines.push_back(fmt::format("#{} {}: {}f ({:.3f}) {:.1f}ms -{:.2f} +{:.2f}{}",
        g.index + 1, typeOf(in), rounded(window), window, window / 0.24,
        early.ok * g.unit / 1000.0, late.ok * g.unit / 1000.0, capped ? " limit" : ""));
    nextInput(pl);
}

static void trialDone(PlayLayer* pl, bool lived) {
    if (g.phase == Phase::Baseline) {
        if (!lived) return close(pl, "Replay did not match your run (desync). Record again.");
        g.phase = Phase::Search;
        g.index = 0;
        return beginInput(pl);
    }
    if (g.side < 0) {
        if (lived) {
            auto const& in = g.rec[g.index];
            g.rows.push_back(fmt::format("{},{},{:.3f},not_required,,,,",
                g.index + 1, typeOf(in), in.pos / 1000.0));
            g.lines.push_back(fmt::format("#{} {}: not needed", g.index + 1, typeOf(in)));
            return nextInput(pl);
        }
        g.side = 0;
        return advance(pl);
    }
    auto& e = g.edge[g.side];
    if (lived) e.ok = g.offset;
    else e.fail = g.offset;
    advance(pl);
}

static void finishInputCapture(int endTick) {
    g.end = endTick;
    std::erase_if(g.rec, [](Input const& in) { return tickOf(in.pos) > g.end; });
    g.phase = Phase::Stopped;
}

static void toggle() {
    auto pl = PlayLayer::get();
    if (!pl) return;
    if (g.phase == Phase::Record) return finishInputCapture(g.tick);
    if (g.phase != Phase::Idle) return close(pl, "Cancelled");
    if (!pl->m_isPracticeMode || pl->m_player1->m_isDead) {
        FLAlertLayer::create("Subtick Window",
            "Turn on <cg>Practice Mode</c> first.", "OK")->show();
        return;
    }
    g = State{};
    g.lookahead = Mod::get()->getSavedValue<int64_t>("lookahead", 240);
    g.exact = Mod::get()->getSavedValue<bool>("exact", true);
    g.unit = static_cast<int>(240000 / Mod::get()->getSavedValue<int64_t>("tps", 240000));
    lastLines.clear();
    lastText = "No results yet.";
    g.phase = Phase::Arm;
}

class $modify(GJBaseGameLayer) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (!pl || static_cast<GJBaseGameLayer*>(pl) != this)
            return GJBaseGameLayer::update(dt);

        if (g.phase == Phase::Arm) {
            pl->storeCheckpoint(pl->createCheckpoint());
            g.phase = Phase::Record;
            restart(pl);
            status("RECORDING - die or tap REC / STOP to measure");
            return;
        }
        if (g.phase == Phase::Stopped) {
            if (g.rec.empty()) return close(pl, "No inputs recorded");
            g.phase = Phase::Baseline;
            startTrial(pl);
            g.goal = g.end;
            return;
        }
        if (!analyzing()) return GJBaseGameLayer::update(dt);

        auto budget = Mod::get()->getSavedValue<int64_t>("budget", 12);
        auto stop = std::chrono::steady_clock::now() + std::chrono::milliseconds(budget);
        while (analyzing() && std::chrono::steady_clock::now() < stop) {
            int before = g.tick;
            GJBaseGameLayer::update(1.f / 240.f);
            if (g.tick - before > 2) {
                lastText = "Turn OFF Physics TPS bypass, then record again.";
                return close(pl, lastText);
            }
            if (g.dead) trialDone(pl, false);
            else if (g.tick >= g.goal) trialDone(pl, true);
        }
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (!isHalfTick && (g.phase == Phase::Record || analyzing())) g.tick++;
        g.inCommands = true;
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        g.inCommands = false;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (!g.own) {
            if (analyzing() || g.phase == Phase::Stopped) return;
            if (g.phase == Phase::Record) {
                int tick = g.inCommands ? g.tick : g.tick + 1;
                g.rec.push_back({(std::max(tick, 1) - 1) * SUB, down, button, isPlayer1});
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(PlayerObject) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (!analyzing() || !pl || pl->m_player1 != this ||
            g.next >= g.run.size() || tickOf(g.run[g.next].pos) > g.tick)
            return PlayerObject::update(dt);

        float done = 0.f;
        while (g.next < g.run.size() && tickOf(g.run[g.next].pos) <= g.tick) {
            Input in = g.run[g.next++];
            float frac = tickOf(in.pos) == g.tick ? float(in.pos % SUB) / SUB : 0.f;

            // same rule as Click Between Frames: only split when the input can act now
            bool canAct = m_isOnGround || m_isDashing || m_isDart || m_isBird ||
                m_isShip || m_isSwing || (m_isRobot && !in.down) ||
                (in.down && m_touchingRings->count() > 0);

            if (canAct && frac > done) {
                bool onGround = m_isOnGround;
                float part = dt * (frac - done);
                PlayerObject::update(part);
                if (done == 0.f && ((m_yVelocity < 0) ^ m_isUpsideDown)) m_isOnGround = onGround;
                pl->checkCollisions(this, (m_isOnSlope && !m_isDart) ? dt : 0.f, true);
                PlayerObject::updateRotation(part);
                clearCollisions();
                done = frac;
            }
            send(pl, in.down, in.button, in.p1);
        }
        PlayerObject::update(dt * (1.f - done));
    }

    void clearCollisions() {
        m_collisionLogTop->removeAllObjects();
        m_collisionLogBottom->removeAllObjects();
        m_collisionLogLeft->removeAllObjects();
        m_collisionLogRight->removeAllObjects();
        m_lastCollisionTop = m_lastCollisionBottom = -1;
        m_lastCollisionLeft = m_lastCollisionRight = -1;
    }
};

class $modify(WindowPlayLayer, PlayLayer) {
    static void onModify(auto& self) {
        // see deaths before other mods can swallow them
        (void)self.setHookPriority("PlayLayer::destroyPlayer", Priority::VeryEarly);
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        if (!m_uiLayer) return;

        auto size = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("record-menu"_spr);
        menu->setPosition({0.f, 0.f});

        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("REC / STOP"),
            this, menu_selector(WindowPlayLayer::onRecordTap));
        button->setScale(0.6f);
        button->m_baseScale = 0.6f;
        button->setPosition({size.width - 60.f, size.height - 45.f});
        menu->addChild(button);
        menu->setVisible(m_isPracticeMode);
        m_uiLayer->addChild(menu, 1000);
    }

    void onRecordTap(CCObject*) {
        ::toggle();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (object != m_anticheatSpike) {
            if (analyzing()) { g.dead = true; return; }
            if (g.phase == Phase::Stopped) return;
            if (g.phase == Phase::Record) return finishInputCapture(g.tick - 1);
        }
        PlayLayer::destroyPlayer(player, object);
    }

    void storeCheckpoint(CheckpointObject* checkpoint) {
        if (g.phase == Phase::Idle || g.phase == Phase::Arm)
            PlayLayer::storeCheckpoint(checkpoint);
    }

    void levelComplete() {
        if (analyzing()) { g.tick = g.goal; return; }
        if (g.phase == Phase::Record) return finishInputCapture(g.tick);
        PlayLayer::levelComplete();
    }

    void togglePracticeMode(bool practice) {
        if (!practice) g = State{};
        PlayLayer::togglePracticeMode(practice);
        if (m_uiLayer) {
            if (auto menu = m_uiLayer->getChildByID("record-menu"_spr))
                menu->setVisible(practice);
        }
    }

    void onQuit() {
        g = State{};
        PlayLayer::onQuit();
    }
};

class SubtickPopup : public geode::Popup {
    CCLabelBMFont* m_results = nullptr;
    ButtonSprite* m_mode = nullptr;
    ButtonSprite* m_work = nullptr;
    ButtonSprite* m_look = nullptr;
    ButtonSprite* m_tps = nullptr;
    size_t m_page = 0;
    bool m_closing = false;

    ButtonSprite* addButton(char const* text, float x, float y, SEL_MenuHandler handler, int width = 140) {
        auto sprite = ButtonSprite::create(text, width, true, "bigFont.fnt", "GJ_button_05.png", 30.f, 0.5f);
        auto item = CCMenuItemSpriteExtra::create(sprite, this, handler);
        item->setPosition({x, y});
        m_buttonMenu->addChild(item);
        return sprite;
    }

    void showPage() {
        if (lastLines.empty()) {
            m_results->setString(lastText.c_str());
            return;
        }
        size_t pages = (lastLines.size() + 5) / 6;
        m_page %= pages;
        auto text = fmt::format("Page {}/{}", m_page + 1, pages);
        for (size_t i = m_page * 6; i < std::min(lastLines.size(), m_page * 6 + 6); i++)
            text += "\n" + lastLines[i];
        m_results->setString(text.c_str());
    }

    void refresh() {
        auto mod = Mod::get();
        m_tps->setString(fmt::format("Ticks: {}", mod->getSavedValue<int64_t>("tps", 240000)).c_str());
        m_mode->setString(mod->getSavedValue<bool>("exact", true) ? "Every 0.001" : "Fast search");
        m_work->setString(fmt::format("Work: {}ms", mod->getSavedValue<int64_t>("budget", 12)).c_str());
        m_look->setString(fmt::format("Check: {}t", mod->getSavedValue<int64_t>("lookahead", 240)).c_str());
    }

    bool setup() {
        if (!Popup::init(360.f, 260.f)) return false;
        m_noElasticity = true;
        m_bgSprite->setVisible(false);

        // rounded, see-through panel
        auto panel = cocos2d::extension::CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
        panel->setContentSize({360.f, 260.f});
        panel->setColor({20, 20, 30});
        panel->setOpacity(190);
        panel->setPosition({180.f, 130.f});
        m_mainLayer->addChild(panel, -1);

        auto title = CCLabelBMFont::create("Subtick Window", "goldFont.fnt");
        title->setScale(0.7f);
        title->setPosition({180.f, 238.f});
        m_mainLayer->addChild(title);

        addButton(g.phase == Phase::Idle ? "Record" : "Stop", 95.f, 200.f,
            menu_selector(SubtickPopup::onRecord));
        m_mode = addButton("Mode", 265.f, 200.f, menu_selector(SubtickPopup::onMode));
        m_work = addButton("Work", 95.f, 165.f, menu_selector(SubtickPopup::onWork));
        m_look = addButton("Check", 265.f, 165.f, menu_selector(SubtickPopup::onLook));
        m_tps = addButton("Ticks", 180.f, 130.f, menu_selector(SubtickPopup::onTps), 200);
        addButton("Copy CSV", 180.f, 22.f, menu_selector(SubtickPopup::onCopy));
        addButton("<", 60.f, 22.f, menu_selector(SubtickPopup::onPrev), 40);
        addButton(">", 300.f, 22.f, menu_selector(SubtickPopup::onNext), 40);

        m_results = CCLabelBMFont::create(lastText.c_str(), "chatFont.fnt");
        m_results->setScale(0.55f);
        m_results->setPosition({180.f, 75.f});
        m_mainLayer->addChild(m_results);
        refresh();
        showPage();

        m_mainLayer->setScale(0.3f);
        m_mainLayer->runAction(CCEaseBackOut::create(CCScaleTo::create(0.25f, 1.f)));
        return true;
    }

    void onRecord(CCObject*) {
        auto scene = CCDirector::get()->getRunningScene();
        auto pause = scene->getChildByType<PauseLayer>(0);
        ::toggle();
        removeFromParentAndCleanup(true);
        if (pause) pause->onResume(nullptr);
    }

    void onMode(CCObject*) {
        Mod::get()->setSavedValue("exact", !Mod::get()->getSavedValue<bool>("exact", true));
        refresh();
    }

    void onWork(CCObject*) {
        auto v = Mod::get()->getSavedValue<int64_t>("budget", 12);
        int64_t next = v == 4 ? 12 : v == 12 ? 30 : v == 30 ? 100 : 4;
        Mod::get()->setSavedValue("budget", next);
        refresh();
    }

    void onLook(CCObject*) {
        auto v = Mod::get()->getSavedValue<int64_t>("lookahead", 240);
        int64_t next = v >= 960 ? 120 : v * 2;
        Mod::get()->setSavedValue("lookahead", next);
        refresh();
    }

    void onTps(CCObject*) {
        auto v = Mod::get()->getSavedValue<int64_t>("tps", 240000);
        int64_t next = v >= 240000 ? 240 : v * 10;
        Mod::get()->setSavedValue("tps", next);
        refresh();
    }

    void onPrev(CCObject*) {
        if (lastLines.empty()) return;
        size_t pages = (lastLines.size() + 5) / 6;
        m_page = (m_page + pages - 1) % pages;
        showPage();
    }

    void onNext(CCObject*) {
        m_page++;
        showPage();
    }

    void onCopy(CCObject*) {
        if (!lastCsv.empty()) geode::utils::clipboard::write(lastCsv);
    }

    void onClose(CCObject*) override {
        if (m_closing) return;
        m_closing = true;
        m_mainLayer->runAction(CCSequence::create(
            CCEaseBackIn::create(CCScaleTo::create(0.2f, 0.f)),
            CCCallFunc::create(this, callfunc_selector(SubtickPopup::finishClose)),
            nullptr));
    }

    void finishClose() { Popup::onClose(nullptr); }

public:
    static SubtickPopup* create() {
        auto ret = new SubtickPopup();
        if (ret->setup()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(WindowPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto size = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Subtick"),
            this, menu_selector(WindowPauseLayer::onSubtick));
        button->setID("window-button"_spr);
        button->setPosition({size.width / 2, size.height * 0.57f});
        menu->addChild(button);
        addChild(menu, 100);
    }

    void onSubtick(CCObject*) {
        SubtickPopup::create()->show();
    }
};

$execute {
    listenForKeybindSettingPresses("record-key",
        [](Keybind const&, bool down, bool repeat, double) {
            if (down && !repeat) toggle();
        });
}
