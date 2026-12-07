// Everything that reads or changes the running game.
#pragma once
#include <string>
#include <vector>

namespace game {
struct Cheat { std::string id; bool active; };

void Init(const char* folder);
void Log(const char* format, ...);
// Validates the executable and installs the hooks. Called every frame, does the work once.
void Update();

bool Supported();
bool LevelActive();   // a level (including the title scene) is running
bool OnTitle();       // title screen and main menu
bool Paused();

bool LoadLevel(const char* name);
bool NewGame();
void Pause();
std::vector<std::string> LevelNames();
std::string LevelName();   // the running level, empty if none
int MenuPage();            // page of the game's own menu, 0 if none
unsigned long long Studs();

bool SkipCutscenes();
bool SkipVideos();
void SetSkipCutscenes(bool on);
void SetSkipVideos(bool on);

// Allows control through the local pipe used by the MCP server. Off by default.
bool McpEnabled();
void SetMcpEnabled(bool on);

// Session only: the game does not store active extras in the save.
std::vector<Cheat> Cheats();
void SetCheat(int index, bool on);

// These change the progress of the running game and are saved by it.
void AddStuds(unsigned amount);
int UnlockExtras();
int UnlockCharacters();
int UnlockSpells();
int UnlockGoldBricks();

// While true, the game's own menus receive no input.
void BlockInput(bool block);
}
