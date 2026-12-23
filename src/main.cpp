#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <algorithm>
#include <chrono>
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
    bool exact = false, dead = false, own = false, inCommands = false;
    Edge edge[2];   // 0 = earlier, 1 = later
} g;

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
    std::string csv = "input,type,time_frames,window_frames,window_ms,early,late,limit_hit\n";
    for (auto const& row : g.rows) csv += row + "\n";

    auto path = Mod::get()->getSaveDir() / "windows.csv";
    auto saved = geode::utils::file::writeString(path, csv);
    if (saved.isErr()) log::warn("Could not save the CSV");
    geode::utils::clipboard::write(csv);

    std::sort(g.tight.begin(), g.tight.end());
    std::string text = "Tightest inputs (CSV copied):";
    for (size_t i = 0; i < std::min<size_t>(8, g.tight.size()); i++)
        text += "\n" + g.tight[i].second;
    close(pl, text);
}

static void startTrial(PlayLayer* pl) {
    g.run = g.rec;
    if (g.phase == Phase::Search) {
        g.run[g.index].pos += g.side == 0 ? -g.offset : g.offset;
        status(fmt::format("Measuring input {}/{}", g.index + 1, g.rec.size()));
    }
    restart(pl);
}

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
    double window = (early.ok + late.ok + 1) / 1000.0;
    bool capped = early.fail < 0 || late.fail < 0;
    char const* type = in.down ? "press" : "release";

    g.rows.push_back(fmt::format("{},{},{:.3f},{:.3f},{:.4f},{:.3f},{:.3f},{}",
        g.index + 1, type, in.pos / 1000.0, window, window / 0.24,
        early.ok / 1000.0, late.ok / 1000.0, capped ? "yes" : "no"));
    g.tight.push_back({window, fmt::format("#{} {} @{}: {}{:.3f}f",
        g.index + 1, type, tickOf(in.pos), capped ? ">=" : "", window)});

    if (++g.index >= g.rec.size()) return report(pl);

    // bounds: stay between the neighbouring inputs
    int pos = g.rec[g.index].pos;
    g.goal = std::min(g.end, tickOf(pos) + g.lookahead);
    int lo = g.rec[g.index - 1].pos;
    int hi = g.goal * SUB - 1;
    if (g.index + 1 < g.rec.size()) hi = std::min(hi, g.rec[g.index + 1].pos);
    g.edge[0] = {0, -1, std::max(0, pos - lo)};
    g.edge[1] = {0, -1, std::max(0, hi - pos)};
    g.side = 0;
    advance(pl);
}

static void trialDone(PlayLayer* pl, bool lived) {
    if (g.phase == Phase::Baseline) {
        if (!lived) return close(pl, "Replay did not match your run (desync). Record again.");
        g.phase = Phase::Search;
        g.index = 0;
        g.side = 0;
        int pos = g.rec[0].pos;
        g.goal = std::min(g.end, tickOf(pos) + g.lookahead);
        int hi = g.goal * SUB - 1;
        if (g.rec.size() > 1) hi = std::min(hi, g.rec[1].pos);
        g.edge[0] = {0, -1, pos};
        g.edge[1] = {0, -1, std::max(0, hi - pos)};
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
    g.lookahead = Mod::get()->getSettingValue<int64_t>("lookahead");
    g.exact = Mod::get()->getSettingValue<bool>("exact");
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

        auto stop = std::chrono::steady_clock::now() + std::chrono::milliseconds(12);
        while (analyzing() && std::chrono::steady_clock::now() < stop) {
            GJBaseGameLayer::update(1.f / 240.f);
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

class $modify(WindowPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // own menu in the empty middle of the pause screen
        auto size = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create(g.phase == Phase::Idle ? "Record" : "Stop"),
            this, menu_selector(WindowPauseLayer::onWindow));
        button->setID("window-button"_spr);
        button->setPosition({size.width / 2, size.height * 0.57f});
        menu->addChild(button);
        addChild(menu, 100);
    }

    void onWindow(CCObject*) {
        ::toggle();
        onResume(nullptr);
    }
};

$execute {
    listenForKeybindSettingPresses("record-key",
        [](Keybind const&, bool down, bool repeat, double) {
            if (down && !repeat) toggle();
        });
}
