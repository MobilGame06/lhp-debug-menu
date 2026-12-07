// Menu content, layout and input. Drawing is done by render.cpp.
#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace menu {
struct Rect {
    float x, y, w, h;
    bool Has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

enum class Check { None, Off, On };
struct Row { std::wstring label; Check check; bool enabled; };

constexpr int pageCount = 4, groupCount = 8;
extern const wchar_t* const pageNames[pageCount];
extern const wchar_t* const groupNames[groupCount];

struct Layout {
    Rect panel, openButton, pages[pageCount], groups[groupCount], list, intro, action, back;
    float scale = 1, rowHeight = 32;
    int visible = 1;
};

struct View {
    bool open, hint;
    int page, group, selected, scroll, hover;
    std::vector<Row> rows;
    std::wstring caption, status, actionLabel;
    bool statusIsError, showGroups, showIntro, intro;
    Layout layout;
};

void SetScreen(float backBufferWidth, float backBufferHeight, const Rect& viewport);
// Runs queued actions and updates the menu from the game state. Call once per frame.
void Update();
View Snapshot();
bool IsOpen();
void Open();
void Close();
std::wstring CheatLabel(const std::string& id);
bool HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
}
