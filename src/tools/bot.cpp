#include "hacks.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/utils/file.hpp>
#include <map>
#include <sstream>

struct Input { int f, down, button, p1; float x1, y1, x2, y2; double v1, v2; };
static std::vector<Input> macro;
static size_t cursor = 0;
static bool injecting = false;
static bool recording() { return on("record") && !on("play"); }
static void fix(PlayerObject* p, float x, float y, double v) {
    if (!p) return;
    p->setPosition({x, y});
    p->m_yVelocity = v;
}

class $modify(BotBase, GJBaseGameLayer) {
    bool inLevel() { return static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this; }
    void handleButton(bool down, int button, bool p1) {
        bool here = inLevel();
        if (here && on("play") && !injecting && cursor < macro.size()) return;
        Input in{static_cast<int>(m_gameState.m_currentProgress), down, button, p1};
        if (m_player1) { in.x1 = m_player1->getPositionX(); in.y1 = m_player1->getPositionY(); in.v1 = m_player1->m_yVelocity; }
        if (m_player2) { in.x2 = m_player2->getPositionX(); in.y2 = m_player2->getPositionY(); in.v2 = m_player2->m_yVelocity; }
        GJBaseGameLayer::handleButton(down, button, p1);
        if (!here) return;
        if (down) st::clicks.push_back(seconds());
        if (recording()) macro.push_back(in);
    }
    void processCommands(float dt, bool half, bool last) {
        bool here = inLevel();
        if (here && on("play")) {
            while (cursor < macro.size() && macro[cursor].f <= static_cast<int>(m_gameState.m_currentProgress)) {
                auto in = macro[cursor++];
                if (on("framefix")) { fix(m_player1, in.x1, in.y1, in.v1); fix(m_player2, in.x2, in.y2, in.v2); }
                injecting = true;
                this->handleButton(in.down, in.button, in.p1);
                injecting = false;
            }
        }
        GJBaseGameLayer::processCommands(dt, half, last);
        if (here && on("noclip")) { st::total++; st::bad += st::hit; }
        st::hit = false;
    }
    void toggleFlipped(bool flip, bool noEffects) {
        if (!on("nomirror")) GJBaseGameLayer::toggleFlipped(flip, noEffects);
    }
};

class $modify(BotPlayLayer, PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        if (on("autopractice")) this->togglePracticeMode(true);
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        int now = m_gameState.m_currentProgress;
        st::total = st::bad = 0;
        cursor = 0;
        while (cursor < macro.size() && macro[cursor].f < now) ++cursor;
        if (!recording()) return;
        // Practice recording: drop inputs after the checkpoint, then release anything still held
        std::erase_if(macro, [now](Input const& in) { return in.f >= now; });
        std::map<std::pair<int, int>, bool> held;
        for (auto& in : macro) held[{in.button, in.p1}] = in.down;
        for (auto& [key, down] : held) if (down) this->handleButton(false, key.first, key.second);
    }
    bool shouldDrawDebugHitboxes() { return on("hitboxes") || PlayLayer::shouldDrawDebugHitboxes(); }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (on("nobar") && m_progressBar) m_progressBar->setVisible(false);
        if (m_percentageLabel) {
            if (on("nopercent")) m_percentageLabel->setVisible(false);
            if (on("decimals")) m_percentageLabel->setString(fmt::format("{:.2f}%", this->getCurrentPercent()).c_str());
        }
        if (on("notrail")) for (auto p : {m_player1, m_player2}) if (p && p->m_waveTrail) p->m_waveTrail->setVisible(false);
        if (on("hitboxes") && m_debugDrawNode) {
            m_isDebugDrawEnabled = true;
            m_debugDrawNode->setVisible(true);
            this->updateDebugDraw();
        } else if (m_isDebugDrawEnabled && !m_isPracticeMode) {
            m_isDebugDrawEnabled = false;
            if (m_debugDrawNode) m_debugDrawNode->setVisible(false);
        }
    }
};

static void botAlert(char const* text) {
    FLAlertLayer::create("Bot", text, "OK")->show();
}

void botFile(bool save) {
    auto pl = PlayLayer::get();
    if (!pl) return botAlert("Open a level first, then pause.");
    auto path = Mod::get()->getSaveDir() / fmt::format("{}.mbot", pl->m_level->m_levelID.value());
    if (save) {
        if (macro.empty()) return botAlert("Nothing recorded yet.");
        std::ostringstream out;
        out.precision(17);
        for (auto& i : macro) out << i.f << ' ' << i.down << ' ' << i.button << ' ' << i.p1 << ' ' << i.x1 << ' ' << i.y1 << ' ' << i.x2 << ' ' << i.y2 << ' ' << i.v1 << ' ' << i.v2 << '\n';
        auto written = geode::utils::file::writeString(path, out.str());
        return botAlert(written.isOk() ? "Macro saved." : "Could not save.");
    }
    auto result = geode::utils::file::readString(path);
    if (result.isErr()) return botAlert("No saved macro for this level.");
    std::istringstream text(result.unwrap());
    macro.clear();
    cursor = 0;
    Input i;
    while (text >> i.f >> i.down >> i.button >> i.p1 >> i.x1 >> i.y1 >> i.x2 >> i.y2 >> i.v1 >> i.v2) macro.push_back(i);
    botAlert("Macro loaded. Turn on Play, then restart.");
}

static AddHack record_add({"Replay", "record", "Record"});
static AddHack play_add({"Replay", "play", "Play"});
static AddHack framefix_add({"Replay", "framefix", "Frame fix"});
static AddHack autopractice_add({"Replay", "autopractice", "Auto practice"});
