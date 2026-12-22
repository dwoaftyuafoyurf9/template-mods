// The Code menu: translucent glass panel, Claude-orange accents, animated.
#include "Core.hpp"
#include "Theme.hpp"

#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>

using namespace geode::prelude;

namespace code {
namespace {

constexpr float kW = 480.f;
constexpr float kH = 280.f;
constexpr float kSideX = 10.f;
constexpr float kSideW = 108.f;
constexpr float kContentX = 128.f;
constexpr float kContentW = 342.f;
constexpr float kContentTop = kH - 46.f;
constexpr float kContentBottom = 30.f;
constexpr float kRowH = 26.f;
constexpr float kValueH = 30.f;
constexpr float kGap = 5.f;
constexpr float kColW = 167.f;
constexpr float kSuper = 4.f; // scale9 supersampling so small pills keep round corners

CCScale9Sprite* panel(float w, float h, ccColor3B c, GLubyte op) {
    auto s = CCScale9Sprite::create("square02_001.png", {0, 0, 80, 80});
    s->setContentSize({w * kSuper, h * kSuper});
    s->setScale(1.f / kSuper);
    s->setColor(c);
    s->setOpacity(op);
    return s;
}

CCLabelBMFont* label(std::string const& text, float scale, ccColor3B c, char const* font = "chatFont.fnt") {
    auto l = CCLabelBMFont::create(text.c_str(), font);
    l->setScale(scale);
    l->setColor(c);
    return l;
}

void fitLabel(CCLabelBMFont* l, float base, float maxW) {
    float w = l->getContentSize().width;
    float s = base;
    if (w * base > maxW && w > 0.f) s = maxW / w;
    l->setScale(s);
}

void cascade(CCNode* n) {
    if (auto r = typeinfo_cast<CCRGBAProtocol*>(n)) r->setCascadeOpacityEnabled(true);
    if (auto ch = n->getChildren()) {
        CCObject* o;
        CCARRAY_FOREACH(ch, o) {
            if (auto c = typeinfo_cast<CCNode*>(o)) cascade(c);
        }
    }
}

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool matches(std::string const& q, char const* name, char const* desc) {
    if (q.empty()) return true;
    return lower(name).find(q) != std::string::npos || lower(desc).find(q) != std::string::npos;
}

struct Place {
    char kind;   // 't' toggle, 'v' value, 'a' action
    int idx;
    float x, yTop, w, h;
};

class CodeMenu;
CodeMenu* s_inst = nullptr;
Cat s_lastCat = Cat::Global;

class CodeMenu : public Popup, public TextInputDelegate {
protected:
    CCNodeRGBA* m_root = nullptr;
    CCScale9Sprite* m_glass = nullptr;
    CCScale9Sprite* m_hilite = nullptr;
    CCNodeRGBA* m_spark = nullptr;
    CCScale9Sprite* m_cursor = nullptr;
    CCLabelBMFont* m_info = nullptr;
    CCLabelBMFont* m_chip = nullptr;
    CCTextInputNode* m_search = nullptr;
    ScrollLayer* m_scroll = nullptr;
    CCMenu* m_rowMenu = nullptr;
    std::vector<CCMenuItemSpriteExtra*> m_cats;
    std::vector<CCNode*> m_accentNodes;
    Cat m_cat = Cat::Global;
    std::string m_query;
    bool m_closing = false;
    bool m_switching = false;
    float m_clock = 0.f;

    struct ToggleRow { int idx; CCScale9Sprite* track; CCScale9Sprite* knob; float w; };
    std::vector<ToggleRow> m_toggles;
    std::vector<std::pair<int, CCLabelBMFont*>> m_valueLabels;

    float baseScale() const { return val(V::MenuScale) / 100.f; }

    float catY(int i) const { return kH - 66.f - i * (28.f + 4.f); }

    bool init() {
        if (!Popup::init(kW, kH, "square02_001.png")) return false;
        m_noElasticity = true;
        m_bgSprite->setVisible(false);
        m_closeBtn->setVisible(false);
        m_cat = on(T::KeepTab) ? s_lastCat : Cat::Global;

        this->buildChrome();
        this->rebuildRows(false);
        this->schedule(schedule_selector(CodeMenu::tick), 0.f);
        return true;
    }

    // ───────────────────────── chrome ─────────────────────────
    void buildChrome() {
        auto accent = theme::accent();

        m_root = CCNodeRGBA::create();
        m_root->setContentSize({kW, kH});
        m_root->setAnchorPoint({.5f, .5f});
        m_root->setPosition({kW / 2.f, kH / 2.f});
        m_root->setScale(baseScale());
        m_mainLayer->addChild(m_root);

        // glass body
        m_glass = panel(kW, kH, theme::glass(), theme::glassOpacity());
        m_glass->setPosition({kW / 2.f, kH / 2.f});
        m_root->addChild(m_glass, 0);

        // soft inner sheen (a second, lighter plate near the top gives the "frosted" feel)
        auto sheen = panel(kW - 8.f, 40.f, {255, 226, 205}, 16);
        sheen->setPosition({kW / 2.f, kH - 24.f});
        m_root->addChild(sheen, 1);

        // header divider + sidebar divider (accent)
        auto hdiv = panel(kW - 24.f, 1.2f, accent, 150);
        hdiv->setPosition({kW / 2.f, kH - 42.f});
        m_root->addChild(hdiv, 2);
        m_accentNodes.push_back(hdiv);
        auto vdiv = panel(1.2f, kH - 82.f, accent, 90);
        vdiv->setPosition({kContentX - 5.f, (kH - 42.f + 22.f) / 2.f});
        m_root->addChild(vdiv, 2);
        m_accentNodes.push_back(vdiv);

        // spark logo: three rotated bars (generic asterisk)
        m_spark = CCNodeRGBA::create();
        m_spark->setContentSize({0, 0});
        m_spark->setPosition({26.f, kH - 22.f});
        for (int i = 0; i < 3; ++i) {
            auto bar = panel(17.f, 3.4f, accent, 255);
            bar->setRotation(60.f * i);
            m_spark->addChild(bar);
            m_accentNodes.push_back(bar);
        }
        m_root->addChild(m_spark, 3);

        // title with terminal cursor
        auto title = label("Code", 0.62f, theme::cream(), "bigFont.fnt");
        title->setAnchorPoint({0.f, .5f});
        title->setPosition({44.f, kH - 22.f});
        m_root->addChild(title, 3);
        m_cursor = panel(5.f, 13.f, accent, 255);
        m_cursor->setPosition({44.f + title->getScaledContentSize().width + 7.f, kH - 22.f});
        m_root->addChild(m_cursor, 3);
        m_accentNodes.push_back(m_cursor);

        // safe mode chip
        m_chip = label("SAFE MODE", 0.42f, accent, "chatFont.fnt");
        m_chip->setPosition({182.f, kH - 22.f});
        m_chip->setVisible(false);
        m_root->addChild(m_chip, 3);
        m_accentNodes.push_back(m_chip);

        // search field
        auto sbg = panel(150.f, 20.f, {255, 236, 222}, 30);
        sbg->setPosition({kW - 118.f, kH - 22.f});
        m_root->addChild(sbg, 3);
        m_search = CCTextInputNode::create(128.f, 20.f, "Search", "chatFont.fnt");
        m_search->setPosition({kW - 118.f, kH - 22.f});
        m_search->setLabelPlaceholderColor({160, 148, 138});
        m_search->setLabelNormalColor(theme::cream());
        m_search->setMaxLabelLength(24);
        m_search->setAllowedChars(" abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/-+.");
        m_search->setDelegate(this);
        m_search->setScale(0.8f);
        m_root->addChild(m_search, 4);

        // close button
        auto closeMenu = CCMenu::create();
        closeMenu->setPosition({0, 0});
        closeMenu->setContentSize({kW, kH});
        closeMenu->ignoreAnchorPointForPosition(false);
        closeMenu->setAnchorPoint({0, 0});
        auto cs = CCNodeRGBA::create();
        cs->setContentSize({20.f, 20.f});
        auto cbg = panel(20.f, 20.f, theme::accent(), 90);
        cbg->setPosition({10.f, 10.f});
        cs->addChild(cbg);
        m_accentNodes.push_back(cbg);
        auto cx = label("x", 0.55f, theme::cream());
        cx->setPosition({10.f, 10.5f});
        cs->addChild(cx);
        auto closeItem = CCMenuItemSpriteExtra::create(cs, this, menu_selector(CodeMenu::onClose));
        closeItem->setPosition({kW - 20.f, kH - 22.f});
        closeMenu->addChild(closeItem);
        m_root->addChild(closeMenu, 5);

        // sidebar highlight (moves between categories)
        m_hilite = panel(kSideW, 28.f, accent, 80);
        m_hilite->setPosition({kSideX + kSideW / 2.f, catY((int)m_cat)});
        m_root->addChild(m_hilite, 2);
        m_accentNodes.push_back(m_hilite);

        // sidebar buttons
        auto side = CCMenu::create();
        side->setPosition({0, 0});
        side->setContentSize({kW, kH});
        side->ignoreAnchorPointForPosition(false);
        side->setAnchorPoint({0, 0});
        for (int i = 0; i < kCatCount; ++i) {
            auto spr = CCNodeRGBA::create();
            spr->setContentSize({kSideW, 28.f});
            auto l = label(kCatNames[i], 0.55f, theme::cream());
            l->setAnchorPoint({0.f, .5f});
            l->setPosition({14.f, 14.f});
            spr->addChild(l);
            auto item = CCMenuItemSpriteExtra::create(spr, this, menu_selector(CodeMenu::onCategory));
            item->m_scaleMultiplier = 1.06f;
            item->setTag(i);
            item->setPosition({kSideX + kSideW / 2.f, catY(i)});
            side->addChild(item);
            m_cats.push_back(item);
        }
        m_root->addChild(side, 4);

        // info line + hint
        m_info = label("", 0.4f, theme::muted());
        m_info->setAnchorPoint({0.f, .5f});
        m_info->setPosition({kContentX, 15.f});
        m_root->addChild(m_info, 3);
        auto hint = label("Tab to open / close", 0.36f, theme::muted());
        hint->setAnchorPoint({0.f, .5f});
        hint->setPosition({kSideX + 4.f, 15.f});
        m_root->addChild(hint, 3);

        cascade(m_root);

        // scroll area (added after cascade(): it must not inherit the root fade chain)
        m_scroll = ScrollLayer::create(CCSize{kContentW, kContentTop - kContentBottom});
        m_scroll->setPosition({kContentX, kContentBottom});
        m_root->addChild(m_scroll, 4);
    }

    // ───────────────────────── rows ─────────────────────────
    CCNode* makeToggleSprite(int idx, float w, ToggleRow& out) {
        auto const& info = kToggles[idx];
        bool state = on((T)idx);
        auto spr = CCNodeRGBA::create();
        spr->setContentSize({w, kRowH});
        auto bg = panel(w, kRowH, {255, 236, 222}, 22);
        bg->setPosition({w / 2.f, kRowH / 2.f});
        spr->addChild(bg);
        if (info.cheat) {
            auto bar = panel(2.4f, 12.f, theme::accent(), 200);
            bar->setPosition({3.f, kRowH / 2.f});
            spr->addChild(bar);
        }
        auto name = label(info.name, 0.42f, theme::cream());
        name->setAnchorPoint({0.f, .5f});
        name->setPosition({10.f, kRowH / 2.f});
        fitLabel(name, 0.42f, w - 52.f);
        spr->addChild(name);

        float cx = w - 22.f;
        out.track = panel(27.f, 13.f, state ? theme::accent() : theme::offTrack(), 255);
        out.track->setPosition({cx, kRowH / 2.f});
        spr->addChild(out.track);
        out.knob = panel(9.f, 9.f, theme::cream(), 255);
        out.knob->setPosition({state ? cx + 7.f : cx - 7.f, kRowH / 2.f});
        spr->addChild(out.knob);
        out.idx = idx;
        out.w = w;
        return spr;
    }

    CCNode* makeActionSprite(int idx, float w) {
        auto spr = CCNodeRGBA::create();
        spr->setContentSize({w, kRowH});
        auto bg = panel(w, kRowH, theme::accent(), 105);
        bg->setPosition({w / 2.f, kRowH / 2.f});
        spr->addChild(bg);
        auto l = label(kActions[idx].name, 0.44f, theme::cream());
        l->setPosition({w / 2.f, kRowH / 2.f + 0.5f});
        fitLabel(l, 0.44f, w - 12.f);
        spr->addChild(l);
        return spr;
    }

    CCMenuItemSpriteExtra* smallButton(char const* text, int tag, float x, float y, CCMenu* menu) {
        auto spr = CCNodeRGBA::create();
        spr->setContentSize({18.f, 18.f});
        auto bg = panel(18.f, 18.f, {255, 236, 222}, 44);
        bg->setPosition({9.f, 9.f});
        spr->addChild(bg);
        auto l = label(text, 0.42f, theme::cream());
        l->setPosition({9.f, 9.5f});
        spr->addChild(l);
        auto item = CCMenuItemSpriteExtra::create(spr, this, menu_selector(CodeMenu::onValStep));
        item->m_scaleMultiplier = 1.12f;
        item->setTag(tag);
        item->setPosition({x, y});
        menu->addChild(item);
        return item;
    }

    void rebuildRows(bool animate) {
        m_scroll->m_contentLayer->removeAllChildren();
        m_toggles.clear();
        m_valueLabels.clear();
        m_rowMenu = nullptr;

        bool searching = !m_query.empty();
        std::vector<int> vals, acts, togs;
        for (int i = 0; i < (int)V::Count; ++i) {
            auto const& v = kValues[i];
            if ((searching || v.cat == m_cat) && matches(m_query, v.name, v.desc)) vals.push_back(i);
        }
        for (int i = 0; i < (int)A::Count; ++i) {
            auto const& a = kActions[i];
            if ((searching || a.cat == m_cat) && matches(m_query, a.name, a.desc)) acts.push_back(i);
        }
        for (int i = 0; i < (int)T::Count; ++i) {
            auto const& t = kToggles[i];
            if ((searching || t.cat == m_cat) && matches(m_query, t.name, t.desc)) togs.push_back(i);
        }

        // layout (top-down offsets)
        std::vector<Place> places;
        float y = 0.f;
        auto group = [&](std::vector<int> const& ids, char kind, float h, int perRow) {
            if (ids.empty()) return;
            float cw = perRow == 1 ? kContentW - 8.f : kColW;
            for (size_t n = 0; n < ids.size(); ++n) {
                int col = (int)(n % perRow);
                if (n > 0 && col == 0) y += h + kGap;
                float x = 2.f + col * (kColW + 8.f);
                places.push_back({kind, ids[n], x, y, cw, h});
            }
            y += h + kGap + 4.f;
        };
        group(vals, 'v', kValueH, 1);
        group(acts, 'a', kRowH, 2);
        group(togs, 't', kRowH, 2);

        float viewH = kContentTop - kContentBottom;
        float contentH = std::max(y + 4.f, viewH);
        m_scroll->m_contentLayer->setContentSize({kContentW, contentH});

        m_rowMenu = CCMenu::create();
        m_rowMenu->setContentSize({kContentW, contentH});
        m_rowMenu->ignoreAnchorPointForPosition(false);
        m_rowMenu->setAnchorPoint({0, 0});
        m_rowMenu->setPosition({0, 0});
        m_scroll->m_contentLayer->addChild(m_rowMenu);

        float mul = theme::animMul();
        int order = 0;
        auto reveal = [&](CCNode* item) {
            cascade(item);
            if (animate && mul > 0.f) {
                if (auto r = typeinfo_cast<CCRGBAProtocol*>(item)) r->setOpacity(0);
                item->setPositionX(item->getPositionX() + 22.f);
                float d = std::min(order, 18) * 0.022f * mul;
                item->runAction(CCSequence::create(
                    CCDelayTime::create(d),
                    CCSpawn::create(
                        CCEaseExponentialOut::create(CCMoveBy::create(0.28f * mul, {-22.f, 0.f})),
                        CCFadeTo::create(0.2f * mul, 255),
                        nullptr),
                    nullptr));
            }
            ++order;
        };

        for (auto const& p : places) {
            float cx = p.x + p.w / 2.f;
            float cy = contentH - p.yTop - p.h / 2.f;
            if (p.kind == 't') {
                ToggleRow tr{};
                auto spr = makeToggleSprite(p.idx, p.w, tr);
                auto item = CCMenuItemSpriteExtra::create(spr, this, menu_selector(CodeMenu::onToggle));
                item->m_scaleMultiplier = 1.03f;
                item->setTag(p.idx);
                item->setPosition({cx, cy});
                m_rowMenu->addChild(item);
                m_toggles.push_back(tr);
                reveal(item);
            }
            else if (p.kind == 'a') {
                auto spr = makeActionSprite(p.idx, p.w);
                auto item = CCMenuItemSpriteExtra::create(spr, this, menu_selector(CodeMenu::onAction));
                item->m_scaleMultiplier = 1.03f;
                item->setTag(p.idx);
                item->setPosition({cx, cy});
                m_rowMenu->addChild(item);
                reveal(item);
            }
            else {
                auto const& info = kValues[p.idx];
                // value rows are a container: static background + small buttons
                auto holder = CCMenu::create();
                holder->setContentSize({p.w, p.h});
                holder->ignoreAnchorPointForPosition(false);
                holder->setAnchorPoint({.5f, .5f});
                holder->setPosition({cx, cy});
                auto bg = panel(p.w, p.h, {255, 236, 222}, 22);
                bg->setPosition({p.w / 2.f, p.h / 2.f});
                holder->addChild(bg, -1);
                if (info.cheat) {
                    auto bar = panel(2.4f, 14.f, theme::accent(), 200);
                    bar->setPosition({3.f, p.h / 2.f});
                    holder->addChild(bar, -1);
                }
                auto name = label(info.name, 0.45f, theme::cream());
                name->setAnchorPoint({0.f, .5f});
                name->setPosition({10.f, p.h / 2.f});
                fitLabel(name, 0.45f, p.w - 190.f);
                holder->addChild(name, -1);

                float my = p.h / 2.f;
                bool isChoice = info.choices != nullptr;
                if (!isChoice) smallButton("<<", p.idx * 10 + 0, p.w - 146.f, my, holder);
                smallButton("<", p.idx * 10 + 1, p.w - 126.f, my, holder);
                smallButton(">", p.idx * 10 + 2, p.w - 34.f, my, holder);
                if (!isChoice) smallButton(">>", p.idx * 10 + 3, p.w - 14.f, my, holder);

                // value text (tap = reset to default)
                auto vs = CCNodeRGBA::create();
                vs->setContentSize({72.f, 18.f});
                auto vl = label(valueText((V)p.idx), 0.45f, theme::accentSoft());
                vl->setPosition({36.f, 9.5f});
                vs->addChild(vl);
                auto vitem = CCMenuItemSpriteExtra::create(vs, this, menu_selector(CodeMenu::onValStep));
                vitem->m_scaleMultiplier = 1.08f;
                vitem->setTag(p.idx * 10 + 4);
                vitem->setPosition({p.w - 80.f, my});
                holder->addChild(vitem);
                m_valueLabels.push_back({p.idx, vl});

                m_rowMenu->addChild(holder);
                reveal(holder);
            }
        }

        if (places.empty()) {
            auto none = label("Nothing matches that.", 0.5f, theme::muted());
            none->setPosition({kContentW / 2.f, contentH - 30.f});
            m_scroll->m_contentLayer->addChild(none);
        }
        m_scroll->scrollToTop();
    }

    void setInfo(std::string const& name, std::string const& desc, bool cheat) {
        if (!on(T::ShowInfo)) { m_info->setString(""); return; }
        auto text = fmt::format("{}  -  {}{}", name, desc, cheat ? "   [cheat: run is not saved]" : "");
        m_info->setString(text.c_str());
        fitLabel(m_info, 0.4f, kContentW - 4.f);
        m_info->setColor(cheat ? theme::accentSoft() : theme::muted());
    }

    // ───────────────────────── callbacks ─────────────────────────
    void onToggle(CCObject* s) {
        int idx = static_cast<CCNode*>(s)->getTag();
        bool now = !on((T)idx);
        setOn((T)idx, now);
        for (auto& tr : m_toggles) {
            if (tr.idx != idx) continue;
            float mul = std::max(theme::animMul(), 0.001f);
            float cx = tr.w - 22.f;
            auto col = now ? theme::accent() : theme::offTrack();
            tr.knob->stopAllActions();
            tr.track->stopAllActions();
            tr.knob->runAction(CCEaseBackOut::create(CCMoveTo::create(0.16f * mul, {now ? cx + 7.f : cx - 7.f, kRowH / 2.f})));
            tr.track->runAction(CCTintTo::create(0.14f * mul, col.r, col.g, col.b));
        }
        auto const& info = kToggles[idx];
        setInfo(info.name, info.desc, info.cheat);
    }

    void onAction(CCObject* s) {
        int idx = static_cast<CCNode*>(s)->getTag();
        auto const& a = kActions[idx];
        runAction((A)idx);
        if ((A)idx == A::ResetAll) {
            this->refreshTheme();
            this->rebuildRows(false);
        }
        setInfo(a.name, a.desc, false);
    }

    void onValStep(CCObject* s) {
        int tag = static_cast<CCNode*>(s)->getTag();
        int idx = tag / 10;
        int kind = tag % 10;
        auto const& info = kValues[idx];
        float cur = val((V)idx);
        float next = cur;
        if (kind == 4) {
            next = info.def;
        }
        else if (info.choices) {
            int n = info.nChoices;
            int c = (int)std::lround(cur) + (kind == 1 ? -1 : 1);
            next = (float)((c % n + n) % n);
        }
        else {
            float d = info.step * ((kind == 0 || kind == 3) ? 10.f : 1.f);
            next = cur + ((kind == 0 || kind == 1) ? -d : d);
        }
        setVal((V)idx, next);
        for (auto& [i, lbl] : m_valueLabels) {
            if (i == idx) lbl->setString(valueText((V)idx).c_str());
        }
        if ((V)idx == V::MenuOpacity) m_glass->setOpacity(theme::glassOpacity());
        if ((V)idx == V::MenuScale) m_root->setScale(baseScale());
        if ((V)idx == V::Accent) {
            this->refreshTheme();
            this->rebuildRows(false);
        }
        bool cheat = info.cheat && std::abs(val((V)idx) - info.def) > 0.0001f;
        setInfo(info.name, info.desc, cheat);
    }

    void onCategory(CCObject* s) {
        int i = static_cast<CCNode*>(s)->getTag();
        if (m_switching) return;
        if ((Cat)i == m_cat && m_query.empty()) return;
        m_cat = (Cat)i;
        s_lastCat = m_cat;

        if (!m_query.empty()) {
            m_query.clear();
            m_search->setString("");
        }

        float mul = theme::animMul();
        CCPoint to{kSideX + kSideW / 2.f, catY(i)};
        if (mul <= 0.f) {
            m_hilite->setPosition(to);
            this->rebuildRows(false);
            return;
        }
        m_hilite->stopAllActions();
        m_hilite->runAction(CCEaseExponentialOut::create(CCMoveTo::create(0.32f * mul, to)));

        // old rows slide out, new rows slide in
        m_switching = true;
        m_rowMenu->runAction(CCSpawn::create(
            CCEaseIn::create(CCMoveBy::create(0.1f * mul, {-26.f, 0.f}), 2.f),
            nullptr));
        this->runAction(CCSequence::create(
            CCDelayTime::create(0.1f * mul),
            CCCallFunc::create(this, callfunc_selector(CodeMenu::finishSwitch)),
            nullptr));
        if (auto ch = m_rowMenu->getChildren()) {
            CCObject* o;
            CCARRAY_FOREACH(ch, o) {
                if (auto n = typeinfo_cast<CCNode*>(o)) n->runAction(CCFadeTo::create(0.09f * mul, 0));
            }
        }
    }

    void finishSwitch() {
        m_switching = false;
        this->rebuildRows(true);
    }

    void textChanged(CCTextInputNode* node) override {
        m_query = lower(node->getString());
        this->rebuildRows(true);
    }

    void refreshTheme() {
        auto a = theme::accent();
        for (auto n : m_accentNodes) {
            if (auto r = typeinfo_cast<CCRGBAProtocol*>(n)) r->setColor(a);
        }
        m_glass->setOpacity(theme::glassOpacity());
    }

    // ───────────────────────── animation ─────────────────────────
    void tick(float dt) {
        m_clock += dt;
        // terminal-style blinking cursor
        m_cursor->setVisible(std::fmod(m_clock, 1.0f) < 0.6f);
        // safe-mode chip
        bool c = cheating();
        m_chip->setVisible(c);
        if (c) {
            float pulse = 0.65f + 0.35f * std::sin(m_clock * 3.f);
            m_chip->setOpacity((GLubyte)(255 * pulse));
        }
        if (m_spark && theme::animMul() > 0.f) m_spark->setRotation(std::fmod(m_clock * 18.f, 360.f));
    }

    void playIntro() {
        float mul = theme::animMul();
        if (mul <= 0.f) return;
        float base = baseScale();
        m_root->setScale(base * 0.88f);
        m_root->setOpacity(0);
        m_root->runAction(CCSpawn::create(
            CCEaseBackOut::create(CCScaleTo::create(0.34f * mul, base)),
            CCFadeIn::create(0.22f * mul),
            nullptr));
        this->stopAllActions();
        this->setOpacity(0);
        this->runAction(CCFadeTo::create(0.3f * mul, 70));
        for (size_t i = 0; i < m_cats.size(); ++i) {
            auto it = m_cats[i];
            it->setPositionX(it->getPositionX() - 26.f);
            it->runAction(CCSequence::create(
                CCDelayTime::create((0.07f + 0.045f * i) * mul),
                CCEaseExponentialOut::create(CCMoveBy::create(0.32f * mul, {26.f, 0.f})),
                nullptr));
        }
    }

    void finishClose() { Popup::onClose(nullptr); }

public:
    static CodeMenu* create() {
        auto r = new CodeMenu();
        if (r->init()) {
            r->autorelease();
            return r;
        }
        delete r;
        return nullptr;
    }

    ~CodeMenu() override {
        if (s_inst == this) s_inst = nullptr;
    }

    void show() override {
        s_inst = this;
        FLAlertLayer::show();
        this->playIntro();
    }

    void onClose(CCObject* s) override {
        if (m_closing) return;
        m_closing = true;
        float mul = theme::animMul();
        if (mul <= 0.f) {
            Popup::onClose(s);
            return;
        }
        float base = baseScale();
        m_root->runAction(CCSpawn::create(
            CCEaseIn::create(CCScaleTo::create(0.16f * mul, base * 0.94f), 2.f),
            CCFadeOut::create(0.16f * mul),
            nullptr));
        this->runAction(CCFadeTo::create(0.16f * mul, 0));
        this->runAction(CCSequence::create(
            CCDelayTime::create(0.17f * mul),
            CCCallFunc::create(this, callfunc_selector(CodeMenu::finishClose)),
            nullptr));
    }
};

} // namespace

bool menuOpen() { return s_inst != nullptr; }

CCNode* codeButtonSprite() {
    auto spr = CCNodeRGBA::create();
    spr->setContentSize({56.f, 22.f});
    auto bg = panel(56.f, 22.f, theme::glass(), 170);
    bg->setPosition({28.f, 11.f});
    spr->addChild(bg);
    auto edge = panel(56.f, 22.f, theme::accent(), 60);
    edge->setPosition({28.f, 11.f});
    spr->addChild(edge);
    auto l = label("Code", 0.5f, theme::cream());
    l->setPosition({26.f, 11.5f});
    spr->addChild(l);
    auto cur = panel(3.f, 10.f, theme::accent(), 255);
    cur->setPosition({26.f + l->getScaledContentSize().width / 2.f + 5.f, 11.f});
    spr->addChild(cur);
    return spr;
}

void openMenu() {
    if (s_inst) return;
    // Pause first when a level is running so the game doesn't keep going behind the menu.
    if (auto pl = PlayLayer::get()) {
        if (!CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0)) {
            pl->pauseGame(false);
        }
    }
    if (auto m = CodeMenu::create()) m->show();
}

void toggleMenu() {
    if (s_inst) s_inst->onClose(nullptr);
    else openMenu();
}

} // namespace code
