#include "hacks.hpp"
#include <Geode/modify/PlayLayer.hpp>

static void show(CCNode* node, bool visible) { if (node) node->setVisible(visible); }
static ccColor3B rainbow() {
    double t = seconds() * 2.0;
    auto c = [t](double o) { return static_cast<GLubyte>(127 + 127 * std::sin(t + o)); };
    return {c(0), c(2.1), c(4.2)};
}
#define BOTH for (auto p : {pl->m_player1, pl->m_player2}) if (p)

HACK(hidebg, "World", "Hide background") { show(pl->m_background, !enabled); }
HACK(hideground, "World", "Hide ground") { show(pl->m_groundLayer, !enabled); show(pl->m_groundLayer2, !enabled); }
HACK(hidemg, "World", "Hide middleground") { show(pl->m_middleground, !enabled); }
HACK(rainbowbg, "World", "Rainbow background") { if (enabled && pl->m_background) pl->m_background->setColor(rainbow()); }
HACK(darkbg, "World", "Dark background") { if (enabled && pl->m_background) pl->m_background->setColor({20, 20, 20}); }

HACK(noghost, "Player", "No ghost trail") { BOTH show(p->m_ghostTrail, !enabled); }
HACK(noregular, "Player", "No icon trail") { BOTH show(p->m_regularTrail, !enabled); }
HACK(nostreak, "Player", "No ship streak") { BOTH show(p->m_shipStreak, !enabled); }
HACK(nodust, "Player", "No ground dust") { BOTH show(p->m_playerGroundParticles, !enabled); }
HACK(notrailfx, "Player", "No trail particles") { BOTH show(p->m_trailingParticles, !enabled); }
HACK(noshipfx, "Player", "No ship particles") { BOTH { show(p->m_shipClickParticles, !enabled); show(p->m_vehicleGroundParticles, !enabled); } }
HACK(noufofx, "Player", "No UFO particles") { BOTH show(p->m_ufoClickParticles, !enabled); }
HACK(norobotfx, "Player", "No robot particles") { BOTH show(p->m_robotBurstParticles, !enabled); }
HACK(nodashfx, "Player", "No dash particles") { BOTH show(p->m_dashParticles, !enabled); }
HACK(nolandfx, "Player", "No landing dust") { BOTH { show(p->m_landParticles0, !enabled); show(p->m_landParticles1, !enabled); } }
HACK(ghostplayer, "Player", "Ghost player") { BOTH p->setOpacity(enabled ? 90 : 255); }
HACK(rainbowicon, "Player", "Rainbow icon") { if (enabled) BOTH p->setColor(rainbow()); }
HACK(rainbowsecond, "Player", "Rainbow 2nd color") { if (enabled) BOTH p->setSecondColor(rainbow()); }
HACK(rainbowwave, "Player", "Rainbow wave") { if (enabled) BOTH if (p->m_waveTrail) p->m_waveTrail->setColor(rainbow()); }
HACK(rainbowtrail, "Player", "Rainbow trail") { if (enabled) BOTH if (p->m_regularTrail) p->m_regularTrail->setColor(rainbow()); }

LABEL(attempts, "Labels", "Attempt", fmt::format("{}", pl->m_attempts))
LABEL(jumps, "Labels", "Jumps", fmt::format("{}", pl->m_jumps))
LABEL(best, "Labels", "Best", fmt::format("{}%", pl->m_level->m_normalPercent.value()))
LABEL(pbest, "Labels", "Practice best", fmt::format("{}%", static_cast<int>(pl->m_level->m_practicePercent)))
LABEL(lname, "Labels", "Level", std::string(pl->m_level->m_levelName))
LABEL(creator, "Labels", "Creator", std::string(pl->m_level->m_creatorName))
LABEL(lid, "Labels", "Level ID", fmt::format("{}", pl->m_level->m_levelID.value()))
LABEL(stars, "Labels", "Stars", fmt::format("{}", pl->m_level->m_stars.value()))
LABEL(tattempts, "Labels", "Total attempts", fmt::format("{}", pl->m_level->m_attempts.value()))
LABEL(tjumps, "Labels", "Total jumps", fmt::format("{}", pl->m_level->m_jumps.value()))
LABEL(objects, "Labels", "Objects", fmt::format("{}", pl->m_objects ? pl->m_objects->count() : 0))
LABEL(mode, "Labels", "Mode", pl->m_player1->m_isShip ? "Ship" : pl->m_player1->m_isBall ? "Ball" : pl->m_player1->m_isBird ? "UFO" : pl->m_player1->m_isDart ? "Wave" : pl->m_player1->m_isRobot ? "Robot" : pl->m_player1->m_isSpider ? "Spider" : pl->m_player1->m_isSwing ? "Swing" : "Cube")
LABEL(gravity, "Labels", "Gravity", pl->m_player1->m_isUpsideDown ? "Flipped" : "Normal")
LABEL(practice, "Labels", "Practice", pl->m_isPracticeMode ? "Yes" : "No")
LABEL(ltime, "Labels", "Time", fmt::format("{:.1f}s", pl->m_gameState.m_levelTime))
LABEL(step, "Labels", "Step", fmt::format("{}", pl->m_gameState.m_currentProgress))
static std::string today() {
    std::time_t t = std::time(nullptr);
    char buf[11];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", std::localtime(&t));
    return buf;
}
LABEL(date, "Labels", "Date", today())

class $modify(HackPlayLayer, PlayLayer) {
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        static std::set<std::string> active;
        for (auto& h : hacks()) {
            if (!h.apply) continue;
            if (on(h.key.c_str())) { active.insert(h.key); h.apply(this, true); }
            else if (active.erase(h.key)) h.apply(this, false);
        }
    }
};

std::string hackText() {
    std::string text;
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_level || !pl->m_player1) return text;
    for (auto& h : hacks())
        if (h.label && on(h.key.c_str())) text += fmt::format("\n{}: {}", h.name, h.label(pl));
    return text;
}
