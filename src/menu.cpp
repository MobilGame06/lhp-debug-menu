#define NOMINMAX
#include "menu.h"
#include <algorithm>
#include <cstring>
#include <iterator>
#include "destinations.h"
#include "game.h"

namespace menu {
const wchar_t* const pageNames[pageCount] = {L"Levels", L"Game", L"Cheats", L"Unlocks"};
const wchar_t* const groupNames[groupCount] = {L"Year 1", L"Year 2", L"Year 3", L"Year 4", L"Hogwarts", L"Lessons", L"Bonus", L"All Levels"};

namespace {
enum Page { Levels, Game, Cheats, Unlocks };
constexpr int listCount = groupCount + pageCount - 1;

SRWLOCK lock = SRWLOCK_INIT;
struct Guard { Guard() { AcquireSRWLockExclusive(&lock); } ~Guard() { ReleaseSRWLockExclusive(&lock); } };
struct Destination { std::wstring title; std::string start, gameplay; };

std::vector<Destination> groups[groupCount];
std::vector<game::Cheat> cheats;
std::vector<Row> rows;
Layout layout;
bool open = false, wasOpen = false, intro = true, canHint = false, statusIsError = false;
int page = Levels, group = 0, hover = -1, armed = -1, activation = -1;
int selected[listCount] = {}, scroll[listCount] = {};
float screenWidth = 1, screenHeight = 1;
DWORD inputBlockedUntil = 0;
std::wstring status;

struct CheatName { const char* id; const wchar_t* name; };
const CheatName cheatNames[] = {
    {"CHEAT_SILHOUETTES", L"Silhouettes"}, {"CHEAT_ICERINK", L"Ice Rink"}, {"CHEAT_DISGUISES", L"Disguises"},
    {"CHEAT_CARROTWANDS", L"Carrot Wands"}, {"CHEAT_MANDRAKESONG", L"Mandrake Song"},
    {"CHEAT_CHARTOKEN_DETECTOR", L"Character Token Detector"}, {"CHEAT_DOOMEDRECOVERY", L"Fall Rescue"},
    {"CHEAT_CHARACTER_STUDS", L"Character Studs"}, {"CHEAT_SCOREX2", L"Score x2"}, {"CHEAT_SCOREX4", L"Score x4"},
    {"CHEAT_SCOREX6", L"Score x6"}, {"CHEAT_SCOREX8", L"Score x8"}, {"CHEAT_SCOREX10", L"Score x10"},
    {"CHEAT_STUD_MAGNET", L"Stud Magnet"}, {"CHEAT_REGENERATE_HEARTS", L"Regenerate Hearts"},
    {"CHEAT_EXTRAHEARTS", L"Extra Hearts"}, {"CHEAT_INVINCIBILITY", L"Invincibility"},
    {"CHEAT_POWERBRICK_DETECTOR", L"Red Brick Detector"}, {"CHEAT_HAPPYTOKEN_DETECTOR", L"Hogwarts Crest Detector"},
    {"CHEAT_GOLDBRICK_DETECTOR", L"Gold Brick Detector"}, {"CHEAT_CHRISTMAS", L"Christmas"},
    {"CHEAT_COLLECTGHOSTSTUDS", L"Collect Ghost Studs"}, {"CHEAT_FASTMAGIC", L"Fast Magic"}, {"CHEAT_FASTDIG", L"Fast Dig"},
};

enum Unlock { Studs100k, Studs1m, Studs100m, Extras, Characters, Spells, GoldBricks, Everything, unlockCount };
const wchar_t* const unlockNames[unlockCount] = {
    L"Add 100,000 studs", L"Add 1,000,000 studs", L"Add 100,000,000 studs", L"Unlock all extras",
    L"Unlock all characters", L"Unlock all shop spells", L"Redeem all gold brick codes", L"Unlock everything (without studs)",
};

int ListIndex() { return page == Levels ? group : groupCount + page - 1; }

void BuildCatalog() {
    static bool built = false;
    if (!built) {
        for (const auto& d : kDestinations) {
            int index = !std::strcmp(d.category, "story") ? d.year - 1 :
                !std::strcmp(d.category, "hub") || !std::strcmp(d.category, "hogwarts") ? 4 :
                !std::strcmp(d.category, "lesson") ? 5 : 6;
            std::wstring title = d.title;
            if (index == 5) title = L"Year " + std::to_wstring(d.year) + L": " + title;
            groups[index].push_back({title, d.startLevel, d.gameplayLevel});
        }
        built = true;
    }
    if (groups[groupCount - 1].empty())
        for (const auto& name : game::LevelNames())
            groups[groupCount - 1].push_back({std::wstring(name.begin(), name.end()), name, name});
}

void BuildRows() {
    rows.clear();
    bool active = game::LevelActive(), progress = active && !game::OnTitle();
    if (page == Levels) {
        for (const auto& d : groups[group]) rows.push_back({d.title, Check::None, active});
    } else if (page == Game) {
        rows.push_back({L"New game (title screen and main menu)", Check::None, active && game::OnTitle()});
        rows.push_back({L"Skip all cutscenes", game::SkipCutscenes() ? Check::On : Check::Off, true});
        rows.push_back({L"Skip all videos", game::SkipVideos() ? Check::On : Check::Off, true});
        rows.push_back({L"Allow control through MCP", game::McpEnabled() ? Check::On : Check::Off, true});
    } else if (page == Cheats) {
        cheats = game::Cheats();
        for (const auto& cheat : cheats)
            rows.push_back({CheatLabel(cheat.id), cheat.active ? Check::On : Check::Off, true});
        if (!cheats.empty()) rows.push_back({L"Turn all extras off", Check::None, true});
    } else {
        for (int i = 0; i < unlockCount; ++i)
            rows.push_back({armed == i ? std::wstring(unlockNames[i]) + L"  -  press again to confirm" : unlockNames[i], Check::None, progress});
    }
}

void Clamp() {
    int list = ListIndex(), count = int(rows.size()), visible = std::max(1, layout.visible);
    selected[list] = std::clamp(selected[list], 0, std::max(0, count - 1));
    scroll[list] = std::clamp(scroll[list], 0, std::max(0, count - visible));
    if (selected[list] < scroll[list]) scroll[list] = selected[list];
    if (selected[list] >= scroll[list] + visible) scroll[list] = selected[list] - visible + 1;
}

void Select(int index) {
    selected[ListIndex()] = index;
    if (armed != index) armed = -1;
    Clamp();
}

void Show(int newPage, int newGroup) {
    page = (newPage + pageCount) % pageCount;
    group = (newGroup + groupCount) % groupCount;
    hover = armed = -1;
    status.clear();
    BuildRows();
    Clamp();
}

void SetOpen(bool value) {
    open = value && game::Supported();
    hover = armed = activation = -1;
    status.clear();
}

void Report(const std::wstring& text, bool error = false) { status = text; statusIsError = error; }

void RunUnlock(int index) {
    std::wstring done;
    auto count = [](int n, const wchar_t* what) { return std::to_wstring(n) + L" " + what; };
    switch (index) {
        case Studs100k: game::AddStuds(100000); done = L"Added 100,000 studs."; break;
        case Studs1m: game::AddStuds(1000000); done = L"Added 1,000,000 studs."; break;
        case Studs100m: game::AddStuds(100000000); done = L"Added 100,000,000 studs."; break;
        case Extras: done = count(game::UnlockExtras(), L"extras unlocked."); break;
        case Characters: done = count(game::UnlockCharacters(), L"new characters unlocked."); break;
        case Spells: done = count(game::UnlockSpells(), L"new spells unlocked."); break;
        case GoldBricks: done = count(game::UnlockGoldBricks(), L"new gold brick codes redeemed."); break;
        default:
            done = count(game::UnlockExtras(), L"extras, ") + count(game::UnlockCharacters(), L"characters, ") +
                count(game::UnlockSpells(), L"spells, ") + count(game::UnlockGoldBricks(), L"gold bricks.");
    }
    Report(done);
}

void Run(int index) {
    if (index < 0 || index >= int(rows.size()) || !rows[index].enabled) return;
    status.clear();
    if (page == Levels) {
        const Destination& d = groups[group][index];
        if (game::LoadLevel((intro ? d.start : d.gameplay).c_str())) {
            SetOpen(false);
            inputBlockedUntil = GetTickCount() + 250;
        } else Report(L"This level is not available in this version of the game.", true);
    } else if (page == Game) {
        if (index == 0) {
            if (game::NewGame()) {
                SetOpen(false);
                inputBlockedUntil = GetTickCount() + 250;
            }
        } else if (index == 1) game::SetSkipCutscenes(!game::SkipCutscenes());
        else if (index == 2) game::SetSkipVideos(!game::SkipVideos());
        else game::SetMcpEnabled(!game::McpEnabled());
    } else if (page == Cheats) {
        if (index < int(cheats.size())) game::SetCheat(index, !cheats[index].active);
        else for (int i = 0; i < int(cheats.size()); ++i) if (cheats[i].active) game::SetCheat(i, false);
    } else if (armed == index) {
        armed = -1;
        RunUnlock(index);
    } else armed = index;
}

std::wstring Caption() {
    if (page == Levels) {
        std::wstring caption = group < 4 ? L"Year " + std::to_wstring(group + 1) + L" - story chapters" :
            group == 4 ? L"Hogwarts and hub areas" : group == groupCount - 1 ? L"Internal level files, some need a matching game state" : groupNames[group];
        return caption + L"  (" + std::to_wstring(rows.size()) + L")";
    }
    if (page == Game) return L"Game flow and remote control. These settings are remembered.";
    if (page == Cheats) return L"All extras, free to toggle. Not stored in your save.";
    return L"Changes your save and cannot be undone. Load or start a game first.";
}

void Arrange(const Rect& viewport) {
    float scale = std::min({1.7f, viewport.w / 970.f, viewport.h / 710.f});
    float x = viewport.x + (viewport.w - 920 * scale) * .5f, y = viewport.y + (viewport.h - 650 * scale) * .5f;
    auto r = [&](float px, float py, float w, float h) { return Rect{x + px * scale, y + py * scale, w * scale, h * scale}; };
    layout.scale = scale;
    layout.panel = r(0, 0, 920, 650);
    layout.openButton = {viewport.x + viewport.w - 264 * scale, viewport.y + viewport.h - 50 * scale, 250 * scale, 36 * scale};
    for (int i = 0; i < pageCount; ++i) layout.pages[i] = r(float(22 + i * 220), 58, 216, 40);
    for (int i = 0; i < groupCount; ++i) layout.groups[i] = r(float(22 + i * 110), 104, 106, 32);
    bool levels = page == Levels;
    layout.visible = levels ? 11 : 12;
    layout.rowHeight = 32 * scale;
    layout.list = r(22, levels ? 172.f : 140.f, 876, 32.f * layout.visible);
    layout.intro = r(23, 590, 250, 36);
    layout.back = r(508, 590, 150, 38);
    layout.action = r(672, 590, 226, 38);
}
}

std::wstring CheatLabel(const std::string& id) {
    for (const auto& known : cheatNames) if (id == known.id) return known.name;
    return std::wstring(id.begin(), id.end());
}

bool IsOpen() { Guard guard; return open; }
void Open() { Guard guard; SetOpen(true); }
void Close() { Guard guard; SetOpen(false); }

void SetScreen(float backBufferWidth, float backBufferHeight, const Rect& viewport) {
    Guard guard;
    screenWidth = backBufferWidth;
    screenHeight = backBufferHeight;
    Arrange(viewport);
}

void Update() {
    Guard guard;
    BuildCatalog();
    // Opening during play pauses the game, so the character does not react to the menu keys.
    if (open && !wasOpen) game::Pause();
    if (open != wasOpen) {
        inputBlockedUntil = GetTickCount() + 250;
        game::Log(open ? "Menu opened." : "Menu closed.");
        wasOpen = open;
    }
    BuildRows();
    if (activation >= 0) {
        Run(activation);
        activation = -1;
        BuildRows();
    }
    Clamp();
    canHint = game::Supported() && game::LevelActive() && (game::OnTitle() || game::Paused());
    if (inputBlockedUntil && static_cast<LONG>(GetTickCount() - inputBlockedUntil) >= 0) inputBlockedUntil = 0;
    game::BlockInput(open || inputBlockedUntil);
}

View Snapshot() {
    Guard guard;
    int list = ListIndex();
    bool levels = page == Levels;
    return {open, !open && canHint, page, group, selected[list], scroll[list], hover, rows, Caption(), status,
        levels ? L"Start level [Enter]" : L"Select [Enter]", statusIsError, levels, levels, intro, layout};
}

bool HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    Guard guard;
    bool repeat = (lParam & (LPARAM(1) << 30)) != 0;
    if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) {
        if (wParam == VK_F6) {
            if (!repeat) SetOpen(!open);
            return true;
        }
        if (!open || (message == WM_SYSKEYDOWN && wParam == VK_F4)) return false;
        int list = ListIndex(), current = selected[list];
        int step = (GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1;
        switch (wParam) {
            case VK_ESCAPE: SetOpen(false); break;
            case VK_TAB: Show(page + step, group); break;
            case VK_LEFT: if (page == Levels) Show(page, group - 1); else Show(page - 1, group); break;
            case VK_RIGHT: if (page == Levels) Show(page, group + 1); else Show(page + 1, group); break;
            case VK_UP: Select(current - 1); break;
            case VK_DOWN: Select(current + 1); break;
            case VK_PRIOR: scroll[list] -= layout.visible; Select(current - layout.visible); break;
            case VK_NEXT: scroll[list] += layout.visible; Select(current + layout.visible); break;
            case VK_HOME: Select(0); break;
            case VK_END: Select(int(rows.size()) - 1); break;
            case VK_RETURN: if (!repeat) activation = current; break;
            case VK_SPACE:
                if (!repeat) { if (page == Levels) intro = !intro; else activation = current; }
                break;
        }
        return true;
    }
    if (message == WM_KEYUP || message == WM_SYSKEYUP || message == WM_CHAR || message == WM_SYSCHAR)
        return open || wParam == VK_F6;
    if (message == WM_MOUSEWHEEL && open) {
        if (rows.empty()) return true;
        int list = ListIndex(), movement = short(HIWORD(wParam)) / WHEEL_DELTA;
        scroll[list] = std::clamp(scroll[list] - movement * 3, 0, std::max(0, int(rows.size()) - layout.visible));
        selected[list] = std::clamp(selected[list], scroll[list], std::min(int(rows.size()), scroll[list] + layout.visible) - 1);
        armed = -1;
        return true;
    }
    if (message == WM_MOUSEMOVE || message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_LBUTTONDBLCLK) {
        RECT client = {};
        GetClientRect(window, &client);
        float x = float(short(LOWORD(lParam))) * screenWidth / std::max<LONG>(1, client.right - client.left);
        float y = float(short(HIWORD(lParam))) * screenHeight / std::max<LONG>(1, client.bottom - client.top);
        bool click = message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK;
        if (!open) {
            if (click && canHint && layout.openButton.Has(x, y)) { SetOpen(true); return true; }
            return false;
        }
        int list = ListIndex();
        hover = layout.list.Has(x, y) ? scroll[list] + int((y - layout.list.y) / layout.rowHeight) : -1;
        if (hover >= int(rows.size())) hover = -1;
        if (!click) return true;
        for (int i = 0; i < pageCount; ++i) if (layout.pages[i].Has(x, y)) { Show(i, group); return true; }
        if (page == Levels)
            for (int i = 0; i < groupCount; ++i) if (layout.groups[i].Has(x, y)) { Show(page, i); return true; }
        if (hover >= 0) {
            Select(hover);
            // Levels need a double click or the button, everything else reacts to one click.
            if (page != Levels || message == WM_LBUTTONDBLCLK) activation = hover;
        } else if (page == Levels && layout.intro.Has(x, y)) intro = !intro;
        else if (layout.back.Has(x, y)) SetOpen(false);
        else if (layout.action.Has(x, y)) activation = selected[list];
        return true;
    }
    return open && (message == WM_RBUTTONDOWN || message == WM_RBUTTONUP || message == WM_MBUTTONDOWN ||
        message == WM_MBUTTONUP || message == WM_MOUSEHWHEEL);
}
}
