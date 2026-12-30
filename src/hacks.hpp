#pragma once
#include "common.hpp"
#include <set>

struct Hack {
    char const* tab;
    std::string key;
    char const* name;
    std::function<void(PlayLayer*, bool)> apply = nullptr;
    std::function<std::string(PlayLayer*)> label = nullptr;
    char const* setting = nullptr;
    float min = 0, max = 0;
};
inline std::vector<Hack>& hacks() { static std::vector<Hack> list; return list; }
struct AddHack { AddHack(Hack h) { hacks().push_back(std::move(h)); } };

// A new hack in any .cpp file in src/tools/ shows up in the menu by itself
#define HACK(id, tab, name) \
    static void id##_run(PlayLayer* pl, bool enabled); \
    static AddHack id##_add({tab, #id, name, id##_run}); \
    static void id##_run(PlayLayer* pl, bool enabled)
#define LABEL(id, tab, name, ...) \
    static AddHack id##_add({tab, #id, name, nullptr, [](PlayLayer* pl) -> std::string { return __VA_ARGS__; }});

std::string hackText();
