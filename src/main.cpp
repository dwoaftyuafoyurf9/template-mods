#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <algorithm>
#include <cmath>
#include <random>

using namespace geode::prelude;

#include "generator.hpp"

static float unitsPerSecond(Speed speed) {
    switch (speed) {
        case Speed::Slow: return 251.16f;
        case Speed::Fast: return 387.42f;
        case Speed::Faster: return 468.f;
        case Speed::Fastest: return 576.f;
        default: return 311.58f;
    }
}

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
        if (bpm <= 0.f) {
            FLAlertLayer::create("Beat Generator", "BPM could not be read. Check mod.json.", "OK")->show();
            return;
        }
        float beat = 60.f / bpm;
        // where the beat falls once the level's song offset is applied
        float first = std::fmod(
            mod->getSettingValue<int64_t>("offset-ms") / 1000.f
                - m_editorLayer->m_levelSettings->m_songOffset, beat);
        if (first < 0.f) first += beat;

        auto editor = m_editorLayer;
        Generator gen{
            speed, beat, first,
            static_cast<float>(mod->getSettingValue<int64_t>("length")),
            [editor](int id, float x, float y, float rotation) {
                // 90 is the editor Y of the floor
                auto obj = editor->createObject(id, {x, 90.f + y}, true);
                if (obj && rotation != 0.f) obj->setRotation(rotation);
            },
            std::mt19937(static_cast<unsigned>(mod->getSettingValue<int64_t>("seed")))
        };
        gen.run(mod->getSettingValue<bool>("orbs"), mod->getSettingValue<bool>("ship"));

        FLAlertLayer::create("Beat Generator", "Done! Playtest it and save.", "OK")->show();
    }
};
