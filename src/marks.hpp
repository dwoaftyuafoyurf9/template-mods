// Playback overlay: a small floating ring + frame value where each counted input happens,
// a running tally by window size (top left) and a thin path line.
#pragma once

#include "bot.hpp"
#include "counter.hpp"
#include "ui.hpp"

namespace gdbot::marks {

    inline constexpr int kBins = 9;
    inline Ref<CCNode> world;          // moves with the level
    inline Ref<CCNode> hud;            // fixed on screen
    inline CCDrawNode* trailNode = nullptr;
    inline CCLabelBMFont* number[kBins] = {}; // the count, separate so it can flash
    inline CCLabelBMFont* glow[kBins] = {};
    inline CCLabelBMFont* msLbl = nullptr;
    inline CCLabelBMFont* hzLbl = nullptr;
    inline int counts[kBins] = {};
    inline CCPoint lastPos{};
    inline bool hasLast = false;

    inline char const* binName(int i) {
        static char const* n[kBins] = {"0-1", "1-2", "2-3", "3-4", "4-5", "5-6", "6-8", "<10", "<12"};
        return n[i];
    }
    inline ccColor3B binColor(int i) {
        static ccColor3B c[kBins] = {{255, 90, 140}, {255, 75, 50}, {255, 170, 40}, {255, 245, 130},
            {120, 240, 120}, {110, 235, 255}, {85, 170, 255}, {110, 120, 255}, {190, 130, 255}};
        return c[i];
    }
    inline int binOf(double f) {
        double const top[kBins] = {1, 2, 3, 4, 5, 6, 8, 10, 1e9};
        for (int i = 0; i < kBins; i++) if (f < top[i]) return i;
        return kBins - 1;
    }

    inline void clear() {
        if (world) world->removeFromParent();
        if (hud) hud->removeFromParent();
        world = nullptr;
        hud = nullptr;
        trailNode = nullptr;
        hasLast = false;
    }

    inline void build(PlayLayer* pl) {
        clear();
        if (count::rows.empty() || count::rowsFor != Bot::get().name) return;

        world = CCNode::create();
        pl->m_objectLayer->addChild(world, 10000);
        trailNode = CCDrawNode::create();
        world->addChild(trailNode);
        hud = CCNode::create();
        pl->addChild(hud, 999);

        // hug the corner; drop a line only if the bot's own status text is using it
        auto& b = Bot::get();
        bool status = b.showStatus || b.tpsOn || b.fpsOn;
        float top = CCDirector::get()->getWinSize().height - (status ? 32.f : 18.f);
        for (int i = 0; i < kBins; i++) {
            counts[i] = 0;
            float y = top - (kBins - 1 - i) * 23.f; // widest on top
            auto name = ui::label(hud, fmt::format("{}:", binName(i)), "bigFont.fnt", 0.62f,
                {6.f, y}, {0.f, 0.5f}, binColor(i));
            float x = 6.f + name->getContentSize().width * 0.62f + 14.f;
            glow[i] = ui::label(hud, "0", "bigFont.fnt", 0.84f, {x, y}, {0.5f, 0.5f}, {255, 255, 255});
            glow[i]->setOpacity(0);
            number[i] = ui::label(hud, "0", "bigFont.fnt", 0.62f, {x, y}, {0.5f, 0.5f}, binColor(i));
        }
        msLbl = ui::label(hud, "", "bigFont.fnt", 0.62f, {6.f, top - kBins * 23.f}, {0.f, 0.5f}, {255, 255, 255});
        hzLbl = ui::label(hud, "", "bigFont.fnt", 0.62f, {6.f, top - (kBins + 1) * 23.f}, {0.f, 0.5f}, {255, 255, 255});
    }

    inline void ring(CCDrawNode* d, float radius, float thick, ccColor3B col) {
        for (int i = 0; i < 24; i++) {
            float a = 2 * ui::kPi * i / 24, b = 2 * ui::kPi * (i + 1) / 24;
            d->drawSegment(ccp(radius * std::cos(a), radius * std::sin(a)),
                ccp(radius * std::cos(b), radius * std::sin(b)), thick, ui::f4(col));
        }
    }

    // call right after the macro applies an input
    inline void onInput(PlayLayer* pl, uint32_t frame, bool down, bool p1) {
        if (!pl || !world) return;
        auto player = p1 ? pl->m_player1 : pl->m_player2;
        if (!player) return;
        for (auto const& r : count::rows) {
            if (r.frame != frame || r.down != down || r.p1 != p1 || !r.needed) continue;

            int bin = binOf(count::shown(r.window));
            auto col = binColor(bin);
            {
                counts[bin]++;
                auto text = fmt::format("{}", counts[bin]);
                auto n = number[bin];
                n->setString(text.c_str());
                n->stopAllActions();
                n->setColor({255, 255, 255}); // flash white, then fade back to the row colour
                n->setScale(0.85f);
                n->runAction(CCScaleTo::create(0.2f, 0.62f));
                n->runAction(CCSequence::create(CCDelayTime::create(0.4f),
                    CCTintTo::create(0.5f, col.r, col.g, col.b), nullptr));
                auto g = glow[bin];
                g->setString(text.c_str());
                g->stopAllActions();
                g->setOpacity(110);
                g->runAction(CCSequence::create(CCDelayTime::create(0.4f),
                    CCFadeTo::create(0.5f, 0), nullptr));
            }
            double f = std::max(0.001, count::shown(r.window));
            double ms = f / 0.24;
            bool over = r.over; // counting stops there, so only a bound is known
            msLbl->setString((over ? std::string(">50ms") : fmt::format("{:.2f}ms", ms)).c_str());
            hzLbl->setString((over ? std::string("<20Hz") : fmt::format("{}Hz", std::lround(240.0 / f))).c_str());

            auto mark = CCNode::create();
            mark->setPosition(player->getPosition() + ccp(0.f, 8.f));
            auto d = CCDrawNode::create();
            ring(d, 11.f, 3.3f, {0, 0, 0});
            ring(d, 11.f, 2.f, col);
            mark->addChild(d);
            auto text = r.over ? std::string("12+") : count::shownText(r.window);
            if (r.capped && !r.over) text += "~"; // hit a limit: may be wider
            ui::label(mark, text, "bigFont.fnt", 0.5f, {-16.5f, 0.f}, {1.f, 0.5f}, col);
            world->addChild(mark, 1);

            mark->setScale(0.f);
            mark->runAction(CCEaseBackOut::create(CCScaleTo::create(0.2f, 1.f)));
            mark->runAction(CCRepeatForever::create(CCSequence::create(
                CCMoveBy::create(0.6f, ccp(0.f, 3.f)), CCMoveBy::create(0.6f, ccp(0.f, -3.f)), nullptr)));
            return;
        }
    }

    inline void trail(PlayLayer* pl) {
        if (!pl || !trailNode || !pl->m_player1) return;
        auto p = pl->m_player1->getPosition();
        float dist = hasLast ? ccpDistance(lastPos, p) : 0.f;
        if (hasLast && dist < 6.f) return;
        if (hasLast && dist < 60.f) trailNode->drawSegment(lastPos, p, 0.7f, ccColor4F{0.8f, 0.8f, 0.8f, 0.8f});
        lastPos = p;
        hasLast = true;
    }

} // namespace gdbot::marks
