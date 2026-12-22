#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <algorithm>
#include <cmath>
#include <random>

using namespace geode::prelude;

namespace ids {
    constexpr int Block = 1, Spike = 8, ShipPortal = 13, CubePortal = 12, YellowOrb = 36;
}
constexpr float Ground = 90.f;   // editor Y of the floor
constexpr float Cell = 30.f;     // one grid square
constexpr float Airtime = 0.42f; // seconds of a normal cube jump
constexpr float JumpH = 64.f;    // height of a normal cube jump

static float unitsPerSecond(Speed speed) {
    switch (speed) {
        case Speed::Slow: return 251.16f;
        case Speed::Fast: return 387.42f;
        case Speed::Faster: return 468.f;
        case Speed::Fastest: return 576.f;
        default: return 311.58f;
    }
}

struct Generator {
    LevelEditorLayer* editor;
    float speed, beat, offset, end;
    std::mt19937 rng;

    // y is measured from the floor
    void place(int id, float x, float y, float rotation = 0.f) {
        auto obj = editor->createObject(id, {x, Ground + y}, true);
        if (obj && rotation != 0.f) obj->setRotation(rotation);
    }

    int roll(int count) { return static_cast<int>(rng() % count); }

    // first beat at or after x
    float onBeat(float x) {
        return offset + std::ceil(std::max(0.f, x - offset) / beat) * beat;
    }

    // Every pattern: player clicks at x. Returns where the next one may start.
    float spikes(float x, int count) {
        float mid = x + speed * Airtime / 2.f;
        for (int i = 0; i < count; i++)
            place(ids::Spike, mid + (i - (count - 1) / 2.f) * Cell, 15.f);
        return x + speed * Airtime + 60.f;
    }

    // jump, then click the orb (on the half beat when the BPM allows)
    float orbJump(float x) {
        float t = std::clamp(beat / speed / 2.f, 0.18f, 0.32f);
        float p = t / Airtime;
        place(ids::YellowOrb, x + speed * t, 15.f + 4.f * JumpH * p * (1.f - p));
        for (float sx = x + speed * 0.15f; sx <= x + speed * 0.58f; sx += Cell)
            place(ids::Spike, sx, 15.f);
        return x + speed * (t + 0.51f) + 75.f;
    }

    // jump up onto a short platform, then run off it
    float platform(float x) {
        float left = x + speed * Airtime * 0.45f;
        for (int i = 0; i < 4; i++)
            place(ids::Block, left + 15.f + i * Cell, 15.f);
        return left + 120.f + speed * Airtime * 0.75f + 60.f;
    }

    // three spiked corridors, like a ship part
    float shipPart(float x) {
        place(ids::ShipPortal, x, 45.f);
        float cursor = x + std::max(360.f, speed * 1.2f);
        float centre = 165.f;
        float finish = cursor;
        for (int part = 0; part < 3; part++) {
            float start = onBeat(cursor);
            for (int i = 0; i < 8; i++) {
                float bx = start + 15.f + i * Cell;
                place(ids::Block, bx, centre - 105.f);
                place(ids::Spike, bx, centre - 75.f);
                place(ids::Spike, bx, centre + 75.f, 180.f);
                place(ids::Block, bx, centre + 105.f);
            }
            finish = start + 8 * Cell;
            cursor = finish + 150.f;
            centre = std::clamp(centre + (roll(3) - 1) * Cell, 135.f, 195.f);
        }
        // stacked portals so you cannot miss the exit
        for (int i = 0; i < 4; i++)
            place(ids::CubePortal, finish + 150.f, 45.f + i * 90.f);
        return finish + 150.f + speed * 1.2f;
    }

    void run(bool orbs, bool ship) {
        float x = onBeat(speed * 1.5f); // calm start
        int events = 0;
        while (x < end) {
            events++;
            float next;
            // a ship part needs roughly this much room
            float shipRoom = speed * 2.4f + 1400.f;
            if (ship && events % 14 == 8 && x + shipRoom < end) {
                next = shipPart(x);
            } else {
                switch (roll(orbs ? 4 : 3)) {
                    case 0: next = spikes(x, 1); break;
                    case 1: next = spikes(x, 2); break;
                    case 2: next = platform(x); break;
                    default: next = orbJump(x); break;
                }
            }
            x = onBeat(next);
        }
    }
};

class $modify(BeatGenEditorUI, EditorUI) {
    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;

        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("BeatGen"), this,
            menu_selector(BeatGenEditorUI::onBeatGen)
        );
        button->setScale(0.6f);
        auto menu = CCMenu::create();
        menu->addChild(button);
        auto size = CCDirector::get()->getWinSize();
        menu->setPosition({size.width / 2.f, size.height - 55.f});
        menu->setID("beatgen-menu"_spr);
        this->addChild(menu, 100);
        return true;
    }

    void onBeatGen(CCObject*) {
        auto content = fmt::format(
            "BPM: <cy>{}</c>. Use an <cr>empty</c> level: objects are added on top and Undo will not remove them.",
            Mod::get()->getSettingValue<int64_t>("bpm")
        );
        createQuickPopup("Beat Generator", content, "Settings", "Generate",
            [this](auto, bool generate) {
                if (generate) this->generateLevel();
                else openSettingsPopup(Mod::get());
            });
    }

    void generateLevel() {
        auto mod = Mod::get();
        float speed = unitsPerSecond(m_editorLayer->m_levelSettings->m_startSpeed);
        float bpm = static_cast<float>(mod->getSettingValue<int64_t>("bpm"));
        float offset = speed * mod->getSettingValue<int64_t>("offset-ms") / 1000.f;

        // never generate with a missing BPM; say what is wrong instead
        if (bpm <= 0.f) {
            auto why = fmt::format(
                "BPM could not be read. Setting found: {}. Mod version: {}.",
                mod->hasSetting("bpm") ? "yes" : "no", mod->getVersion().toVString()
            );
            FLAlertLayer::create("Beat Generator", why, "OK")->show();
            return;
        }

        Generator gen{
            m_editorLayer, speed, speed * 60.f / bpm, offset,
            speed * mod->getSettingValue<int64_t>("length"),
            std::mt19937(static_cast<unsigned>(mod->getSettingValue<int64_t>("seed")))
        };
        gen.run(mod->getSettingValue<bool>("orbs"), mod->getSettingValue<bool>("ship"));

        FLAlertLayer::create("Beat Generator", "Done! Playtest it and save.", "OK")->show();
    }
};
