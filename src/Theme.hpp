#pragma once
#include "Core.hpp"

namespace code::theme {

// Claude Code palette (terracotta orange on warm charcoal, cream text).
inline cocos2d::ccColor3B accent() {
    switch (choice(V::Accent)) {
        case 1: return {193, 95, 60};     // clay
        case 2: return {227, 193, 150};   // sand
        case 3: return {235, 94, 40};     // ember
        default: return {217, 119, 87};   // Claude orange
    }
}
inline cocos2d::ccColor3B accentSoft() {
    auto a = accent();
    return {(GLubyte)std::min(255, a.r + 28), (GLubyte)std::min(255, a.g + 28), (GLubyte)std::min(255, a.b + 28)};
}
inline cocos2d::ccColor3B glass()  { return {36, 27, 23}; }      // warm charcoal tint
inline cocos2d::ccColor3B cream()  { return {250, 244, 236}; }   // text
inline cocos2d::ccColor3B muted()  { return {176, 163, 152}; }   // secondary text
inline cocos2d::ccColor3B offTrack() { return {96, 84, 78}; }

inline GLubyte glassOpacity() { return (GLubyte)std::round(val(V::MenuOpacity) * 2.55f); }

// Animation duration multiplier. 0 = animations off.
inline float animMul() {
    if (!on(T::MenuAnim)) return 0.f;
    switch (choice(V::AnimSpeed)) {
        case 0: return 0.f;
        case 1: return 0.6f;
        case 3: return 1.7f;
        default: return 1.f;
    }
}

} // namespace code::theme
