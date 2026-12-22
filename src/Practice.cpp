// Startpos switcher + smart startpos.
#include "Core.hpp"

#include <Geode/ui/Notification.hpp>
#include <algorithm>

using namespace geode::prelude;

namespace code {

static std::vector<StartPosObject*> sortedStartpos(PlayLayer* pl) {
    std::vector<StartPosObject*> v;
    if (!pl || !pl->m_startPosObjects) return v;
    CCObject* o;
    CCARRAY_FOREACH(pl->m_startPosObjects, o) {
        if (auto s = typeinfo_cast<StartPosObject*>(o)) v.push_back(s);
    }
    std::sort(v.begin(), v.end(), [](StartPosObject* a, StartPosObject* b) {
        return a->getPositionX() < b->getPositionX();
    });
    return v;
}

int startposCount() {
    return (int)sortedStartpos(PlayLayer::get()).size();
}

int startposIndex() {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_startPosObject) return -1;
    auto v = sortedStartpos(pl);
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] == pl->m_startPosObject) return (int)i;
    }
    return -1;
}

// Cycles: none -> 1 -> 2 -> ... -> n -> none
void switchStartpos(int delta) {
    auto pl = PlayLayer::get();
    if (!pl) return;
    auto v = sortedStartpos(pl);
    if (v.empty()) {
        Notification::create("This level has no startpositions", NotificationIcon::Warning, 1.5f)->show();
        return;
    }
    int n = (int)v.size();
    int slot = startposIndex() + 1 + delta; // slot 0 == "from the start"
    slot = ((slot % (n + 1)) + (n + 1)) % (n + 1);
    int idx = slot - 1;
    pl->switchToStartPosObject(idx < 0 ? nullptr : v[idx]);
    Notification::create(
        idx < 0 ? std::string("Startpos: from the start") : fmt::format("Startpos {}/{}", idx + 1, n),
        NotificationIcon::None, 1.f
    )->show();
}

// Smart Startpos: a startpos only knows the settings the creator typed into it.
// We rebuild those settings from the level itself: begin with the level's own start
// settings, then walk every portal that sits left of the startpos and let the
// right-most one of each family win. GD then applies the settings natively.
void applySmartStartpos() {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_startPosObject || !pl->m_objects) return;
    auto sp = pl->m_startPosObject;
    auto settings = sp->m_startSettings;
    auto level = pl->m_levelSettings;
    if (!settings || !level) return;

    float sx = sp->getPositionX();

    int mode = level->m_startMode;
    bool mini = level->m_startMini;
    bool dual = level->m_startDual;
    bool flipped = level->m_isFlipped;
    bool mirror = level->m_mirrorMode;
    Speed speed = level->m_startSpeed;

    // best (right-most) x seen per family
    float xMode = -1e9f, xMini = -1e9f, xDual = -1e9f, xGrav = -1e9f, xMirror = -1e9f, xSpeed = -1e9f;

    CCObject* o;
    CCARRAY_FOREACH(pl->m_objects, o) {
        auto obj = typeinfo_cast<GameObject*>(o);
        if (!obj) continue;
        float x = obj->getPositionX();
        if (x >= sx) continue;

        auto take = [&](float& best, auto&& apply) {
            if (x >= best) { best = x; apply(); }
        };

        switch (obj->m_objectType) {
            case GameObjectType::CubePortal:   take(xMode, [&] { mode = 0; }); break;
            case GameObjectType::ShipPortal:   take(xMode, [&] { mode = 1; }); break;
            case GameObjectType::BallPortal:   take(xMode, [&] { mode = 2; }); break;
            case GameObjectType::UfoPortal:    take(xMode, [&] { mode = 3; }); break;
            case GameObjectType::WavePortal:   take(xMode, [&] { mode = 4; }); break;
            case GameObjectType::RobotPortal:  take(xMode, [&] { mode = 5; }); break;
            case GameObjectType::SpiderPortal: take(xMode, [&] { mode = 6; }); break;
            case GameObjectType::SwingPortal:  take(xMode, [&] { mode = 7; }); break;
            case GameObjectType::RegularSizePortal: take(xMini, [&] { mini = false; }); break;
            case GameObjectType::MiniSizePortal:    take(xMini, [&] { mini = true; }); break;
            case GameObjectType::DualPortal: take(xDual, [&] { dual = true; }); break;
            case GameObjectType::SoloPortal: take(xDual, [&] { dual = false; }); break;
            case GameObjectType::InverseGravityPortal: take(xGrav, [&] { flipped = true; }); break;
            case GameObjectType::NormalGravityPortal:  take(xGrav, [&] { flipped = false; }); break;
            case GameObjectType::InverseMirrorPortal:  take(xMirror, [&] { mirror = true; }); break;
            case GameObjectType::NormalMirrorPortal:   take(xMirror, [&] { mirror = false; }); break;
            default: break;
        }
        // speed portals are identified by object id
        switch (obj->m_objectID) {
            case 200:  take(xSpeed, [&] { speed = Speed::Slow; }); break;
            case 201:  take(xSpeed, [&] { speed = Speed::Normal; }); break;
            case 202:  take(xSpeed, [&] { speed = Speed::Fast; }); break;
            case 203:  take(xSpeed, [&] { speed = Speed::Faster; }); break;
            case 1334: take(xSpeed, [&] { speed = Speed::Fastest; }); break;
            default: break;
        }
    }

    settings->m_startMode = mode;
    settings->m_startMini = mini;
    settings->m_startDual = dual;
    settings->m_isFlipped = flipped;
    settings->m_mirrorMode = mirror;
    settings->m_startSpeed = speed;
}

} // namespace code
