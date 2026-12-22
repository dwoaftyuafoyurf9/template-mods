#include "Core.hpp"

#include <chrono>

using namespace geode::prelude;

namespace code {

Stats g;

static std::array<bool, (size_t)T::Count> s_on{};
static std::array<float, (size_t)V::Count> s_val{};
static bool s_cheat = false;
static bool s_fpsTouched = false;

double nowSeconds() {
    using clock = std::chrono::steady_clock;
    static auto start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

static void recomputeCheat() {
    bool c = false;
    for (size_t i = 0; i < (size_t)T::Count && !c; ++i) {
        if (kToggles[i].cheat && s_on[i]) c = true;
    }
    for (size_t i = 0; i < (size_t)V::Count && !c; ++i) {
        if (kValues[i].cheat && std::abs(s_val[i] - kValues[i].def) > 0.0001f) c = true;
    }
    s_cheat = c;
}

static void applyFps() {
    float cap = s_val[(size_t)V::FpsCap];
    if (cap >= 10.f) {
        CCDirector::get()->setAnimationInterval(1.0 / cap);
        s_fpsTouched = true;
    }
    else if (s_fpsTouched) {
        float target = GameManager::get()->m_customFPSTarget;
        CCDirector::get()->setAnimationInterval(1.0 / std::max(target, 60.f));
        s_fpsTouched = false;
    }
}

bool on(T t) { return s_on[(size_t)t]; }
float val(V v) { return s_val[(size_t)v]; }
int choice(V v) { return (int)std::lround(s_val[(size_t)v]); }
int splitCount() { return kSplitCounts[std::clamp(choice(V::FrameSplit), 0, 3)]; }
bool cheating() { return s_cheat; }

void setOn(T t, bool v) {
    s_on[(size_t)t] = v;
    Mod::get()->setSavedValue<bool>(std::string("t.") + kToggles[(size_t)t].key, v);
    recomputeCheat();
}

void setVal(V v, float x) {
    auto const& info = kValues[(size_t)v];
    x = std::clamp(x, info.min, info.max);
    // keep values tidy (no 0.30000001 drift)
    x = std::round(x * 1000.f) / 1000.f;
    s_val[(size_t)v] = x;
    Mod::get()->setSavedValue<double>(std::string("v.") + info.key, (double)x);
    recomputeCheat();
    if (v == V::FpsCap) applyFps();
}

void loadAll() {
    auto mod = Mod::get();
    for (size_t i = 0; i < (size_t)T::Count; ++i) {
        s_on[i] = mod->getSavedValue<bool>(std::string("t.") + kToggles[i].key, kToggles[i].def);
    }
    for (size_t i = 0; i < (size_t)V::Count; ++i) {
        auto const& info = kValues[i];
        float x = (float)mod->getSavedValue<double>(std::string("v.") + info.key, (double)info.def);
        s_val[i] = std::clamp(x, info.min, info.max);
    }
    // Safety: never start the game with a cheat value silently active from a crash/old save.
    recomputeCheat();
    applyFps();
}

void resetAll() {
    for (size_t i = 0; i < (size_t)T::Count; ++i) setOn((T)i, kToggles[i].def);
    for (size_t i = 0; i < (size_t)V::Count; ++i) setVal((V)i, kValues[i].def);
}

std::string valueText(V v) {
    auto const& info = kValues[(size_t)v];
    float x = val(v);
    if (info.choices) {
        return info.choices[std::clamp((int)std::lround(x), 0, info.nChoices - 1)];
    }
    if (info.step >= 1.f) return fmt::format("{}{}", (int)std::lround(x), info.suffix);
    if (info.step >= 0.5f) return fmt::format("{:.1f}{}", x, info.suffix);
    return fmt::format("{:.2f}{}", x, info.suffix);
}

void runAction(A a) {
    auto pl = PlayLayer::get();
    switch (a) {
        case A::Suicide:
            if (pl && pl->m_player1 && !pl->m_player1->m_isDead) {
                g.selfKill = true;
                pl->destroyPlayer(pl->m_player1, pl->m_anticheatSpike);
                g.selfKill = false;
            }
            break;
        case A::RestartLevel:
            if (pl) pl->resetLevel();
            break;
        case A::TogglePractice:
            if (pl) pl->togglePracticeMode(!pl->m_isPracticeMode);
            break;
        case A::PrevStartpos: switchStartpos(-1); break;
        case A::NextStartpos: switchStartpos(+1); break;
        case A::ResetStats: {
            auto best = g.bestRun;
            g = Stats{};
            (void)best;
            break;
        }
        case A::ResetAll: resetAll(); break;
        default: break;
    }
}

} // namespace code

$on_mod(Loaded) {
    code::loadAll();
}
