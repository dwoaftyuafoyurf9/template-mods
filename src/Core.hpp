#pragma once
// Code - registry of every hack / value / action the menu exposes.
// Everything is table-driven: add a line to a table and it shows up in the menu,
// is saved/loaded automatically, and can be queried with on(T::X) / val(V::X).

#include <Geode/Geode.hpp>
#include <array>
#include <cstdint>
#include <deque>

namespace code {

enum class Cat : int { Global, Player, Visual, Practice, Labels, Code };
inline constexpr int kCatCount = 6;
inline constexpr char const* kCatNames[kCatCount] = {
    "Global", "Player", "Visual", "Practice", "Labels", "Code"
};

// ───────────────────────────── toggles ─────────────────────────────
// X(Id, "Name", "Description", Category, isCheat, default)
// isCheat == true  -> turning it on triggers Safe Mode (the run is not saved).
#define CODE_TOGGLES(X) \
    /* ---- Global ---- */ \
    X(SafePopup,      "Safe Mode Notice",       "Show a notice when a run is not saved because cheats were active", Global, false, true) \
    X(NoTransition,   "No Transition",          "Skip scene transition animations", Global, false, false) \
    X(HidePauseBtn,   "Hide Pause Button",      "Hide the in-level pause button", Global, false, false) \
    X(UnlockIcons,    "Unlock All Icons",       "Every icon and vehicle is selectable (local only)", Global, false, false) \
    X(UnlockColors,   "Unlock All Colors",      "Every color is selectable (local only)", Global, false, false) \
    X(SyncAudio,      "Sync Audio To Speed",    "Pitch the audio with the speedhack value", Global, false, true) \
    X(SpeedInLevel,   "Speed In Levels Only",   "Speedhack only applies while a level is open", Global, false, true) \
    X(SplitInLevel,   "Split In Levels Only",   "Frame splitting only applies while a level is open", Global, false, true) \
    /* ---- Player ---- */ \
    X(Noclip,         "Noclip",                 "Survive every collision", Player, true, false) \
    X(NoclipP1,       "Noclip Player 1",        "Only player 1 is immune", Player, true, false) \
    X(NoclipP2,       "Noclip Player 2",        "Only player 2 is immune", Player, true, false) \
    X(NoSpikes,       "No Spikes",              "Spikes and other hazards do not kill you", Player, true, false) \
    X(NoSaws,         "No Animated Hazards",    "Animated hazards (monsters, animated spikes) do not kill you", Player, true, false) \
    X(NoSolids,       "No Solids",              "Walls and blocks do not kill you", Player, true, false) \
    X(NoSlopes,       "No Slopes",              "Slope collisions do not kill you", Player, true, false) \
    X(NoBounds,       "No Floor / Ceiling",     "Ground, ceiling and out of bounds deaths are ignored", Player, true, false) \
    X(NoclipPractice, "Noclip In Practice Only","Noclip hacks only act while in practice mode", Player, false, false) \
    X(JumpHack,       "Jump Hack",              "Jump from anywhere, even in mid air", Player, true, false) \
    X(IgnoreWarp,     "Ignore Time Warp",       "Time warp triggers have no effect", Player, true, false) \
    X(NoDeathFx,      "No Death Effect",        "Skip the explosion when you die", Player, false, false) \
    X(NoSpawnFx,      "No Respawn Flash",       "Skip the respawn effect", Player, false, false) \
    X(NoCircle,       "No Spawn Circle",        "Skip the portal / spawn circle wave", Player, false, false) \
    X(NoGhost,        "No Ghost Trail",         "Disable the ghost trail effect", Player, false, false) \
    X(HideP1,         "Hide Player 1",          "Make player 1 invisible", Player, false, false) \
    X(HideP2,         "Hide Player 2",          "Make player 2 invisible", Player, false, false) \
    X(HideTrail,      "Hide Trail",             "Hide the motion streak", Player, false, false) \
    X(HideWave,       "Hide Wave Trail",        "Hide the wave trail", Player, false, false) \
    X(HideShipStreak, "Hide Vehicle Streak",    "Hide the ship / ufo streak", Player, false, false) \
    X(HideGlow,       "Hide Glow",              "Hide icon glow", Player, false, false) \
    X(HideIcons,      "Hide Icon Sprites",      "Hide the icon body, keep trails", Player, false, false) \
    /* ---- Visual ---- */ \
    X(HideBG,         "Hide Background",        "Hide the level background", Visual, false, false) \
    X(HideGround,     "Hide Ground",            "Hide the ground", Visual, false, false) \
    X(HideGround2,    "Hide Ceiling",           "Hide the second ground / ceiling", Visual, false, false) \
    X(HideMG,         "Hide Middleground",      "Hide the middleground", Visual, false, false) \
    X(HideObjects,    "Hide Level Objects",     "Hide every level object", Visual, false, false) \
    X(HideAttempts,   "Hide Attempts",          "Hide the attempt counter", Visual, false, false) \
    X(HidePercent,    "Hide Percentage",        "Hide the percentage label", Visual, false, false) \
    X(HideProgress,   "Hide Progress Bar",      "Hide the progress bar", Visual, false, false) \
    X(HideStatus,     "Hide Status Label",      "Hide the Testmode / Practice label", Visual, false, false) \
    X(NoGlitter,      "No Glitter",             "Disable background glitter particles", Visual, false, false) \
    X(NoGravFx,       "No Gravity Effect",      "Skip the gravity flip effect", Visual, false, false) \
    X(NoCompleteFx,   "No Complete Effect",     "Skip the level complete fireworks", Visual, false, false) \
    X(ShowHitboxes,   "Show Hitboxes",          "Draw hitboxes at all times", Visual, false, false) \
    X(HitboxTrail,    "Hitbox Trail",           "Draw the player hitbox trail", Visual, false, false) \
    X(HitboxDeath,    "Hitboxes On Death",      "Draw hitboxes only after you die", Visual, false, false) \
    X(PercentDecimals,"Percent Decimals",       "Show the percentage with decimals", Visual, false, false) \
    X(NoSfxTriggers,  "Ignore SFX Triggers",    "SFX triggers do nothing", Visual, false, false) \
    X(NoSongTriggers, "Ignore Song Triggers",   "Song triggers do nothing", Visual, false, false) \
    /* ---- Practice ---- */ \
    X(AutoPractice,   "Start In Practice",      "Levels open in practice mode", Practice, false, false) \
    X(HideCheckpoints,"Hide Checkpoint Buttons","Hide the on-screen checkpoint buttons", Practice, false, false) \
    X(StartposSwitch, "Startpos Switcher",      "Q / E (or the buttons below) switch between startpositions", Practice, false, false) \
    X(SmartStartpos,  "Smart Startpos",         "Starting from a startpos restores gamemode, size, gravity and speed from earlier portals", Practice, false, false) \
    /* ---- Labels ---- */ \
    X(LblFps,         "FPS",                    "Frames per second", Labels, false, false) \
    X(LblCps,         "CPS",                    "Clicks per second", Labels, false, false) \
    X(LblClicks,      "Clicks",                 "Total clicks this attempt", Labels, false, false) \
    X(LblTime,        "Level Time",             "Time in the current attempt", Labels, false, false) \
    X(LblNoclipAcc,   "Noclip Accuracy",        "Percent of steps spent alive while noclipping", Labels, false, false) \
    X(LblNoclipDeaths,"Noclip Deaths",          "Deaths prevented by noclip", Labels, false, false) \
    X(LblPercent,     "Precise Percent",        "Percentage with 2 decimals", Labels, false, false) \
    X(LblPos,         "Position",               "Player 1 X / Y", Labels, false, false) \
    X(LblVel,         "Y Velocity",             "Player 1 vertical velocity", Labels, false, false) \
    X(LblMode,        "Game Mode",              "Current game mode", Labels, false, false) \
    X(LblLevel,       "Level Name",             "Name of the level", Labels, false, false) \
    X(LblId,          "Level ID",               "ID of the level", Labels, false, false) \
    X(LblBest,        "Best Run",               "Best percentage this session", Labels, false, false) \
    X(LblSession,     "Session Time",           "Time since the game started", Labels, false, false) \
    X(LblClock,       "Clock",                  "Your local time", Labels, false, false) \
    X(LblAttempts,    "Attempts",               "Attempt number", Labels, false, false) \
    X(LblSpeed,       "Speedhack",              "Current speed and frame split", Labels, false, false) \
    X(LblStartpos,    "Startpos Index",         "Selected startpos", Labels, false, false) \
    X(LblDual,        "Dual Mode",              "Whether dual mode is active", Labels, false, false) \
    X(LblPlayerSpeed, "Player Speed",           "Player 1 speed multiplier", Labels, false, false) \
    X(LblObjects,     "Object Count",           "Objects in the level", Labels, false, false) \
    /* ---- Code (menu settings) ---- */ \
    X(MenuAnim,       "Menu Animations",        "Animate opening, closing and category changes", Code, false, true) \
    X(ShowInfo,       "Show Info Line",         "Show a description of the last item you touched", Code, false, true) \
    X(ShowButton,     "Show Menu Button",       "Show the Code button in the main and pause menus", Code, false, true) \
    X(KeepTab,        "Remember Category",      "Reopen the menu on the last category", Code, false, true)

struct ToggleInfo {
    char const* key;
    char const* name;
    char const* desc;
    Cat cat;
    bool cheat;
    bool def;
};

enum class T : int {
#define X(id, ...) id,
    CODE_TOGGLES(X)
#undef X
    Count
};

inline constexpr ToggleInfo kToggles[] = {
#define X(id, name, desc, cat, cheat, def) {#id, name, desc, Cat::cat, cheat, def},
    CODE_TOGGLES(X)
#undef X
};
static_assert(sizeof(kToggles) / sizeof(kToggles[0]) == (size_t)T::Count);

// ───────────────────────────── values ─────────────────────────────
inline constexpr char const* kSplitNames[] = {"Off", "1/2 Frame", "1/4 Frame", "1/8 Frame"};
inline constexpr int kSplitCounts[] = {1, 2, 4, 8};
inline constexpr char const* kAccentNames[] = {"Claude Orange", "Clay", "Sand", "Ember"};
inline constexpr char const* kAnimNames[] = {"Off", "Fast", "Normal", "Slow"};
inline constexpr char const* kCornerNames[] = {"Top Left", "Top Right", "Bottom Left", "Bottom Right"};

enum class V : int {
    Speed, FrameSplit, FpsCap, RespawnTime, NoclipFrom, NoclipTo, AutoCheckpoint,
    MenuOpacity, MenuScale, Accent, AnimSpeed, HudScale, HudOpacity, HudCorner,
    Count
};

struct ValueInfo {
    char const* key;
    char const* name;
    char const* desc;
    Cat cat;
    float min, max, def, step;
    bool cheat;              // value != default triggers Safe Mode
    char const* const* choices;  // non-null -> choice value (index)
    int nChoices;
    char const* suffix;
};

inline constexpr ValueInfo kValues[] = {
    {"Speed",        "Speedhack",        "Game speed multiplier (audio follows if enabled)", Cat::Global, 0.01f, 20.f, 1.f, 0.05f, true, nullptr, 0, "x"},
    {"FrameSplit",   "Frame Splitting",  "Cut every frame into 1/2, 1/4 or 1/8 sub-updates for finer input timing", Cat::Global, 0, 3, 0, 1, true, kSplitNames, 4, ""},
    {"FpsCap",       "FPS Cap",          "Rendering frame rate (0 = leave the game setting alone)", Cat::Global, 0, 1000, 0, 10, false, nullptr, 0, ""},
    {"RespawnTime",  "Respawn Time",     "Seconds before respawning after death (0 = vanilla)", Cat::Player, 0, 2, 0, 0.05f, false, nullptr, 0, "s"},
    {"NoclipFrom",   "Noclip From",      "Noclip only works at or after this percent", Cat::Player, 0, 100, 0, 1, false, nullptr, 0, "%"},
    {"NoclipTo",     "Noclip Until",     "Noclip only works up to this percent", Cat::Player, 0, 100, 100, 1, false, nullptr, 0, "%"},
    {"AutoCheckpoint","Auto Checkpoint", "Place a practice checkpoint every N seconds (0 = off)", Cat::Practice, 0, 30, 0, 0.5f, false, nullptr, 0, "s"},
    {"MenuOpacity",  "Menu Opacity",     "How see-through the menu glass is", Cat::Code, 20, 95, 62, 1, false, nullptr, 0, "%"},
    {"MenuScale",    "Menu Scale",       "Size of the menu", Cat::Code, 60, 110, 100, 1, false, nullptr, 0, "%"},
    {"Accent",       "Accent Color",     "Menu accent color", Cat::Code, 0, 3, 0, 1, false, kAccentNames, 4, ""},
    {"AnimSpeed",    "Animation Speed",  "Speed of menu animations", Cat::Code, 0, 3, 2, 1, false, kAnimNames, 4, ""},
    {"HudScale",     "Label Scale",      "Size of the in-level labels", Cat::Labels, 20, 100, 45, 1, false, nullptr, 0, "%"},
    {"HudOpacity",   "Label Opacity",    "Opacity of the in-level labels", Cat::Labels, 10, 100, 85, 1, false, nullptr, 0, "%"},
    {"HudCorner",    "Label Corner",     "Which corner the labels sit in", Cat::Labels, 0, 3, 0, 1, false, kCornerNames, 4, ""},
};
static_assert(sizeof(kValues) / sizeof(kValues[0]) == (size_t)V::Count);

// ───────────────────────────── actions ─────────────────────────────
enum class A : int {
    Suicide, RestartLevel, TogglePractice, PrevStartpos, NextStartpos, ResetStats, ResetAll, Count
};
struct ActionInfo { char const* name; char const* desc; Cat cat; };
inline constexpr ActionInfo kActions[] = {
    {"Suicide",           "Kill the player right now", Cat::Player},
    {"Restart Level",     "Restart the current attempt", Cat::Practice},
    {"Toggle Practice",   "Enter or leave practice mode", Cat::Practice},
    {"Previous Startpos", "Go to the previous startpos", Cat::Practice},
    {"Next Startpos",     "Go to the next startpos", Cat::Practice},
    {"Reset Stats",       "Reset noclip, click and best-run counters", Cat::Labels},
    {"Reset Everything",  "Turn every hack off and restore defaults", Cat::Code},
};
static_assert(sizeof(kActions) / sizeof(kActions[0]) == (size_t)A::Count);

// ───────────────────────────── API ─────────────────────────────
bool on(T t);
void setOn(T t, bool v);
float val(V v);
void setVal(V v, float x);
int choice(V v);                 // val as int index
int splitCount();                // 1/2/4/8
bool cheating();                 // any cheat hack active?
void loadAll();
void resetAll();
void runAction(A a);
std::string valueText(V v);

struct Stats {
    int noclipDeaths = 0;
    uint64_t frames = 0;
    uint64_t deadFrames = 0;
    std::deque<double> clicks;   // timestamps (seconds) for CPS
    double bestRun = 0.0;
    double fps = 60.0;
    bool tainted = false;        // cheats used during this attempt
    bool selfKill = false;       // suicide in progress (never blocked by noclip)
    bool deadThisStep = false;
    bool blockedNotified = false;
};
extern Stats g;
double nowSeconds();

// Startpos helpers (Practice.cpp)
void switchStartpos(int delta);
int startposIndex();             // -1 = none
int startposCount();
void applySmartStartpos();

// Menu entry points (Menu.cpp)
void openMenu();
void toggleMenu();
bool menuOpen();
cocos2d::CCNode* codeButtonSprite();   // pill used by the main / pause menu button

} // namespace code
