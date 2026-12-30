#pragma once
#include <Geode/Geode.hpp>
#include <chrono>
#include <deque>
using namespace geode::prelude;
inline bool on(char const* k) { return Mod::get()->getSavedValue<bool>(k, false); }
inline bool cheating() { return on("noclip") || on("speed") || on("play") || on("hitboxes") || on("nomirror"); }
inline double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
namespace st { inline int total = 0, bad = 0; inline bool hit = false; inline std::deque<double> clicks; }
void botFile(bool save);
