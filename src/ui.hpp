// Small custom UI toolkit for the GDBot menu: smooth rounded rectangles, animated switches,
// vector icons and colour themes. Everything is drawn with CCDrawNode (no sprite sheets), so
// corners are smooth at any size and every colour comes from the active theme.
#pragma once

#include "bot.hpp"
#include <cmath>
#include <vector>

namespace ui {

    inline constexpr float kPi = 3.14159265358979f;

    struct Theme {
        char const* name;
        ccColor3B window, side, row, tile, accent, onAccent, btn, text, dim, line, offTrack, knob;
    };

    inline std::vector<Theme> const& themes() {
        static std::vector<Theme> t = {
            {"Matcha",      {15, 20, 15},   {17, 24, 17},   {28, 37, 28},   {47, 63, 43},    {190, 208, 146}, {18, 26, 14},  {54, 72, 46},    {236, 242, 230}, {150, 168, 140}, {44, 58, 42},    {58, 70, 54},    {235, 240, 230}},
            {"Rose",        {26, 15, 20},   {32, 18, 25},   {44, 26, 34},   {82, 40, 56},    {244, 150, 178}, {40, 14, 24},  {96, 44, 64},    {252, 236, 242}, {190, 150, 165}, {70, 38, 52},    {78, 46, 60},    {250, 235, 240}},
            {"Light Pink",  {251, 238, 244}, {246, 225, 236}, {255, 248, 251}, {244, 205, 223}, {226, 110, 155}, {255, 255, 255}, {240, 190, 212}, {80, 40, 58},    {160, 110, 130}, {235, 205, 220}, {226, 200, 214}, {255, 255, 255}},
            {"Light Green", {238, 246, 232}, {226, 238, 218}, {250, 253, 247}, {200, 224, 184}, {104, 166, 84},  {255, 255, 255}, {196, 222, 178}, {38, 58, 34},    {96, 128, 88},   {208, 226, 198}, {200, 218, 192}, {255, 255, 255}},
            {"Red",         {24, 13, 13},   {30, 15, 15},   {42, 23, 23},   {84, 36, 36},    {240, 92, 92},   {36, 10, 10},  {100, 40, 40},   {252, 236, 236}, {190, 150, 150}, {66, 36, 36},    {76, 46, 46},    {250, 236, 236}},
            {"Ocean",       {12, 18, 27},   {14, 22, 33},   {23, 34, 50},   {38, 60, 90},    {120, 176, 236}, {10, 20, 36},  {40, 66, 100},   {232, 240, 250}, {140, 160, 190}, {36, 52, 76},    {50, 66, 92},    {235, 242, 250}},
        };
        return t;
    }

    // CCDrawNode blends premultiplied, so premultiply here
    inline ccColor4F f4(ccColor3B c, float a = 1.f) {
        return ccColor4F{c.r / 255.f * a, c.g / 255.f * a, c.b / 255.f * a, a};
    }
    inline ccColor3B mix(ccColor3B a, ccColor3B b, float t) {
        return ccColor3B{(GLubyte)(a.r + (b.r - a.r) * t), (GLubyte)(a.g + (b.g - a.g) * t),
                         (GLubyte)(a.b + (b.b - a.b) * t)};
    }

    inline void roundedPoints(std::vector<CCPoint>& pts, float w, float h, float r, int steps = 8) {
        r = std::min(r, std::min(w, h) / 2);
        auto arc = [&](float cx, float cy, float a0) {
            for (int i = 0; i <= steps; i++) {
                float a = a0 + kPi / 2 * i / steps;
                pts.push_back(ccp(cx + r * std::cos(a), cy + r * std::sin(a)));
            }
        };
        arc(w - r, r, -kPi / 2);
        arc(w - r, h - r, 0);
        arc(r, h - r, kPi / 2);
        arc(r, r, kPi);

        // When the height (or width) equals 2r, neighbouring arcs share a point. Zero-length
        // edges make CCDrawNode compute a bad normal and draw little stray lines, so drop them.
        std::vector<CCPoint> clean;
        for (auto const& p : pts) {
            if (clean.empty() || std::fabs(p.x - clean.back().x) > 0.01f || std::fabs(p.y - clean.back().y) > 0.01f) {
                clean.push_back(p);
            }
        }
        if (clean.size() > 1 && std::fabs(clean.front().x - clean.back().x) <= 0.01f
            && std::fabs(clean.front().y - clean.back().y) <= 0.01f) {
            clean.pop_back();
        }
        pts.swap(clean);
    }

    // Smooth rounded rectangle. Anchored at its centre, so setPosition() takes the centre.
    class RRect : public CCDrawNode {
    public:
        static RRect* create(CCSize size, float radius, ccColor3B fill, float alpha = 1.f,
                             ccColor3B border = {0, 0, 0}, float borderAlpha = 0.f) {
            auto r = new RRect;
            if (r->init()) {
                r->autorelease();
                r->m_size = size; r->m_radius = radius;
                r->m_fill = fill; r->m_alpha = alpha;
                r->m_border = border; r->m_borderAlpha = borderAlpha;
                r->setContentSize(size);
                r->setAnchorPoint({0.5f, 0.5f});
                r->redraw();
                return r;
            }
            delete r;
            return nullptr;
        }

        void recolor(ccColor3B fill, float alpha = 1.f) {
            if (fill.r == m_fill.r && fill.g == m_fill.g && fill.b == m_fill.b && alpha == m_alpha) return;
            m_fill = fill; m_alpha = alpha;
            redraw();
        }

        void redraw() {
            this->clear();
            std::vector<CCPoint> pts;
            roundedPoints(pts, m_size.width, m_size.height, m_radius);
            bool hasBorder = m_borderAlpha > 0.f;
            // a thin same-colour fringe anti-aliases the edge
            auto bc = hasBorder ? f4(m_border, m_borderAlpha) : f4(m_fill, m_alpha);
            this->drawPolygon(pts.data(), (unsigned)pts.size(), f4(m_fill, m_alpha), hasBorder ? 1.f : 0.6f, bc);
        }

    protected:
        CCSize m_size{};
        float m_radius = 8.f;
        ccColor3B m_fill{};
        float m_alpha = 1.f;
        ccColor3B m_border{};
        float m_borderAlpha = 0.f;
    };

    // Animated pill switch (34 x 18). Slides + colour-fades when toggled.
    class SwitchNode : public CCNode {
    public:
        static SwitchNode* create(bool on, Theme const& t) {
            auto s = new SwitchNode;
            if (s->init()) {
                s->autorelease();
                s->m_t = t;
                s->m_on = on;
                s->m_v = on ? 1.f : 0.f;
                s->setContentSize({34.f, 18.f});
                s->setAnchorPoint({0.5f, 0.5f});
                s->m_draw = CCDrawNode::create();
                s->addChild(s->m_draw);
                s->redraw();
                return s;
            }
            delete s;
            return nullptr;
        }

        bool isOn() const { return m_on; }

        void setOn(bool on, bool animate) {
            if (on == m_on && (animate ? true : m_v == (on ? 1.f : 0.f))) return;
            m_on = on;
            if (animate) this->scheduleUpdate();
            else { m_v = on ? 1.f : 0.f; redraw(); }
        }

        void update(float dt) override {
            float target = m_on ? 1.f : 0.f;
            m_v += (target - m_v) * std::min(1.f, dt * 18.f);
            if (std::fabs(target - m_v) < 0.01f) {
                m_v = target;
                this->unscheduleUpdate();
            }
            redraw();
        }

    protected:
        Theme m_t{};
        bool m_on = false;
        float m_v = 0.f;
        CCDrawNode* m_draw = nullptr;

        void redraw() {
            m_draw->clear();
            std::vector<CCPoint> pts;
            roundedPoints(pts, 34.f, 18.f, 9.f, 8);
            auto track = mix(m_t.offTrack, m_t.accent, m_v);
            m_draw->drawPolygon(pts.data(), (unsigned)pts.size(), f4(track), 0.6f, f4(track));
            float x = 9.f + (34.f - 18.f) * m_v;
            auto knob = mix(m_t.knob, m_t.onAccent, m_v);
            m_draw->drawDot(ccp(x, 9.f), 6.2f, f4(knob));
        }
    };

    // small vector icons, drawn inside a 22 x 22 box
    enum Icon { IRing, IPlay, IFast, IGauge, IFrame, IClick, IBars, IGhost, ICheck };

    inline void drawIcon(CCDrawNode* d, int type, ccColor3B col, ccColor3B bg) {
        auto c = f4(col);
        CCPoint m = ccp(11.f, 11.f);
        switch (type) {
            case IRing:
                d->drawDot(m, 6.2f, c);
                d->drawDot(m, 3.8f, f4(bg));
                break;
            case IPlay: {
                CCPoint p[3] = {ccp(8.f, 6.f), ccp(8.f, 16.f), ccp(16.f, 11.f)};
                d->drawPolygon(p, 3, c, 0.5f, c);
                break;
            }
            case IFast: {
                CCPoint a[3] = {ccp(5.f, 6.5f), ccp(5.f, 15.5f), ccp(11.f, 11.f)};
                CCPoint b[3] = {ccp(11.f, 6.5f), ccp(11.f, 15.5f), ccp(17.f, 11.f)};
                d->drawPolygon(a, 3, c, 0.5f, c);
                d->drawPolygon(b, 3, c, 0.5f, c);
                break;
            }
            case IGauge: {
                CCPoint prev = ccp(11.f + 6.f * std::cos(kPi * 1.1f), 8.f + 6.f * std::sin(kPi * 1.1f));
                for (int i = 1; i <= 8; i++) {
                    float a = kPi * (1.1f - 1.2f * i / 8.f);
                    CCPoint cur = ccp(11.f + 6.f * std::cos(a), 8.f + 6.f * std::sin(a));
                    d->drawSegment(prev, cur, 0.8f, c);
                    prev = cur;
                }
                d->drawSegment(ccp(11.f, 8.f), ccp(14.f, 12.f), 0.8f, c);
                break;
            }
            case IFrame: {
                float k = 6.f, e = 2.6f;
                for (int sx = -1; sx <= 1; sx += 2) {
                    for (int sy = -1; sy <= 1; sy += 2) {
                        CCPoint corner = ccp(11.f + sx * k, 11.f + sy * k);
                        d->drawSegment(corner, ccp(corner.x - sx * e, corner.y), 0.8f, c);
                        d->drawSegment(corner, ccp(corner.x, corner.y - sy * e), 0.8f, c);
                    }
                }
                break;
            }
            case IClick: {
                CCPoint p[3] = {ccp(8.f, 16.f), ccp(8.f, 6.f), ccp(15.f, 11.f)};
                d->drawPolygon(p, 3, c, 0.5f, c);
                d->drawDot(ccp(15.f, 15.f), 0.9f, c);
                d->drawDot(ccp(17.f, 12.f), 0.9f, c);
                break;
            }
            case IBars:
                d->drawSegment(ccp(6.f, 7.f), ccp(6.f, 15.f), 1.1f, c);
                d->drawSegment(ccp(11.f, 6.f), ccp(11.f, 16.f), 1.1f, c);
                d->drawSegment(ccp(16.f, 9.f), ccp(16.f, 13.f), 1.1f, c);
                break;
            case IGhost: {
                d->drawDot(ccp(11.f, 12.f), 5.5f, c);
                d->drawSegment(ccp(5.5f, 12.f), ccp(5.5f, 5.5f), 1.f, c);
                d->drawSegment(ccp(16.5f, 12.f), ccp(16.5f, 5.5f), 1.f, c);
                d->drawDot(ccp(9.2f, 12.5f), 1.1f, f4(bg));
                d->drawDot(ccp(12.8f, 12.5f), 1.1f, f4(bg));
                break;
            }
            case ICheck:
                d->drawSegment(ccp(6.f, 11.f), ccp(9.5f, 7.5f), 1.1f, c);
                d->drawSegment(ccp(9.5f, 7.5f), ccp(16.f, 15.f), 1.1f, c);
                break;
        }
    }

    // clean thin line (separators / dividers) -- a segment, not a squashed rounded rect
    inline CCDrawNode* line(CCNode* parent, CCPoint a, CCPoint b, float thickness, ccColor3B col) {
        auto d = CCDrawNode::create();
        d->drawSegment(a, b, thickness / 2.f, f4(col));
        parent->addChild(d);
        return d;
    }

    inline CCLabelBMFont* label(CCNode* parent, std::string const& text, char const* font, float scale,
                                CCPoint pos, CCPoint anchor, ccColor3B col) {
        auto l = CCLabelBMFont::create(text.c_str(), font);
        l->setScale(scale);
        l->setAnchorPoint(anchor);
        l->setPosition(pos);
        l->setColor(col);
        parent->addChild(l);
        return l;
    }

} // namespace ui
