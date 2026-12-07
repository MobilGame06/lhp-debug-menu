// The retail Steam executable is unpacked by Steam itself before Direct3DCreate9.
// All addresses below are checked against the expected code before they are used.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "game.h"
#include "pad.h"

namespace game {
namespace {
using u32 = std::uint32_t;
using GuiInputFn = void(__cdecl*)(int, int);
using MenuInputFn = int(__cdecl*)(unsigned, unsigned, unsigned, unsigned, float, int, int, int, int);
using QueueResumeFn = void(__thiscall*)(void*, int, int);
using PlayMovieFn = int(__cdecl*)(const char*, void*, void*, int, int, int, int);

namespace address {
constexpr u32 menu = 0xF4C724, framework = 0xF54CD8, frontend = 0xF1EE30, scene = 0xF72448;
constexpr u32 levelTable = 0xF761A4, levelCount = 0xF761B0, levelRequest = 0xE28F18;
constexpr u32 skipAllowed = 0xF762F8, skipForced = 0xF762F9;
constexpr u32 cheatTable = 0xF723E0, cheatCount = 0xF723E4;
constexpr u32 characterCount = 0xF763E0, characterState = 0xF763EC;
constexpr u32 saveData = 0xF15080, spellMask = 0xF1507C, spellTable = 0xE0F8D8, goldCodeCount = 0xF718A4;
constexpr u32 studsOffset = 0x1A78, goldCodesOffset = 0x1A48;
constexpr u32 resolveLevel = 0x78C9E0, requestLevel = 0x7910C0, closeMenu = 0x66FCA0, resume = 0x6FECD0;
constexpr u32 pause = 0x536350, newGame = 0x67E5A0, setCheat = 0x74D1E0, buyExtra = 0x74D560;
constexpr u32 unlockCharacter = 0x7DFC60, playMovie = 0x88EDC0;
constexpr u32 startUnsaved = 0x66FD80;
constexpr u32 guiInput = 0x668350, menuInput = 0x67CEC0, queueResume = 0x536410;
}

struct Signature { u32 at; unsigned char length, bytes[15]; };
const Signature signatures[] = {
    {address::resolveLevel, 10, {0x53,0x56,0x33,0xF6,0x39,0x35,0xB0,0x61,0xF7,0x00}},
    {address::requestLevel, 9, {0x8B,0x44,0x24,0x04,0x89,0x01,0xC2,0x08,0x00}},
    {address::closeMenu, 8, {0xA1,0xD8,0x4C,0xF5,0x00,0x53,0x33,0xDB}},
    {address::resume, 15, {0xA1,0xD8,0x4C,0xF5,0x00,0xC7,0x80,0x8C,0x14,0,0,0,0,0,0}},
    {address::pause, 10, {0x56,0x8B,0xF1,0x83,0xBE,0xA4,0,0,0,0}},
    {address::startUnsaved, 12, {0xA1,0xBC,0xF3,0xF3,0x00,0x80,0x48,0x40,0x08,0x83,0xCA,0xFF}},
    {address::newGame, 7, {0x8B,0x0D,0xD8,0x62,0xF9,0x00,0x56}},
    {address::setCheat, 10, {0xA1,0xF8,0x78,0xE2,0x00,0x8B,0x48,0x04,0x56,0x33}},
    {address::buyExtra, 10, {0x83,0x7C,0x24,0x08,0x00,0x8B,0x4C,0x24,0x04,0x56}},
    {address::unlockCharacter, 7, {0x56,0x8B,0x74,0x24,0x08,0x85,0xF6}},
    {address::playMovie, 7, {0x81,0xEC,0x04,0x01,0x00,0x00,0x56}},
    {address::guiInput, 13, {0x64,0xA1,0,0,0,0,0x6A,0xFF,0x68,0x88,0xD7,0xC2,0}},
    {address::menuInput, 6, {0x83,0xEC,0x54,0x53,0x33,0xDB}},
    {0xAC2422, 6, {0xFF,0x25,0x30,0xED,0x0D,0x01}},   // XInputGetState import thunk
    {0xAC241C, 6, {0xFF,0x25,0x34,0xED,0x0D,0x01}},   // XInputGetCapabilities import thunk
    {address::queueResume, 10, {0x56,0x8B,0xF1,0x83,0xBE,0xA4,0,0,0,0}},
};

char folder[MAX_PATH] = {}, settingsPath[MAX_PATH] = {};
bool supported = false, checked = false;
bool skipCutscenes = false, skipVideos = false;
std::atomic<bool> mcpEnabled{false};
std::atomic<bool> blocked{false};
GuiInputFn originalGuiInput;
MenuInputFn originalMenuInput;
QueueResumeFn originalQueueResume;
PlayMovieFn originalPlayMovie;

bool Readable(u32 at, std::size_t bytes) {
    MEMORY_BASIC_INFORMATION info = {};
    if (!at || !VirtualQuery(reinterpret_cast<void*>(at), &info, sizeof(info))) return false;
    return info.State == MEM_COMMIT && !(info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
        at + bytes <= reinterpret_cast<u32>(info.BaseAddress) + info.RegionSize;
}
template<typename T = u32> T Read(u32 at, T fallback = T{}) {
    return Readable(at, sizeof(T)) ? *reinterpret_cast<T*>(at) : fallback;
}
template<typename T> void Write(u32 at, T value) {
    if (Readable(at, sizeof(T))) *reinterpret_cast<T*>(at) = value;
}
template<typename Fn> Fn Function(u32 at) { return reinterpret_cast<Fn>(at); }

void __cdecl GuiInput(int event, int player) {
    if (!blocked) originalGuiInput(event, player);
}
int __cdecl MenuInput(unsigned held, unsigned pressed, unsigned held2, unsigned pressed2, float time, int a, int b, int c, int d) {
    if (blocked) held = pressed = held2 = pressed2 = 0;
    return originalMenuInput(held, pressed, held2, pressed2, time, a, b, c, d);
}
void __fastcall QueueResume(void* self, void*, int a, int b) {
    if (!blocked) originalQueueResume(self, a, b);
}
// Zero is the player's regular result for a movie that was not shown.
int __cdecl PlayMovie(const char* name, void* width, void* height, int a, int b, int c, int skippable) {
    if (skipVideos) { Log("Skipped video %s.", name ? name : "?"); return 0; }
    return originalPlayMovie(name, width, height, a, b, c, skippable);
}

void* Detour(u32 at, void* replacement, std::size_t length) {
    auto entry = reinterpret_cast<unsigned char*>(at);
    auto trampoline = static_cast<unsigned char*>(VirtualAlloc(nullptr, length + 5, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!trampoline) return nullptr;
    std::memcpy(trampoline, entry, length);
    trampoline[length] = 0xE9;
    *reinterpret_cast<std::int32_t*>(trampoline + length + 1) = static_cast<std::int32_t>((entry + length) - (trampoline + length + 5));
    DWORD old;
    if (!VirtualProtect(trampoline, length + 5, PAGE_EXECUTE_READ, &old) ||
        !VirtualProtect(entry, length, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(trampoline, 0, MEM_RELEASE);
        return nullptr;
    }
    entry[0] = 0xE9;
    *reinterpret_cast<std::int32_t*>(entry + 1) = static_cast<std::int32_t>(static_cast<unsigned char*>(replacement) - (entry + 5));
    std::fill(entry + 5, entry + length, static_cast<unsigned char>(0x90));
    FlushInstructionCache(GetCurrentProcess(), entry, length);
    DWORD ignored;
    VirtualProtect(entry, length, old, &ignored);
    return trampoline;
}

void Validate() {
    auto image = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    if (reinterpret_cast<u32>(image) != 0x400000) { Log("Unsupported image base; mod disabled."); return; }
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(image);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(image + dos->e_lfanew);
    bool match = nt->FileHeader.Machine == IMAGE_FILE_MACHINE_I386 && nt->FileHeader.TimeDateStamp == 0x4C051B18;
    for (const auto& s : signatures)
        if (match && std::memcmp(reinterpret_cast<void*>(s.at), s.bytes, s.length)) {
            Log("Code mismatch at %08X.", s.at);
            match = false;
        }
    Log("LHP Debug Menu 1.0; executable %s; PE timestamp %08X", match ? "verified" : "unsupported", nt->FileHeader.TimeDateStamp);
    if (!match) return;
    originalGuiInput = reinterpret_cast<GuiInputFn>(Detour(address::guiInput, reinterpret_cast<void*>(&GuiInput), 6));
    originalMenuInput = reinterpret_cast<MenuInputFn>(Detour(address::menuInput, reinterpret_cast<void*>(&MenuInput), 6));
    originalQueueResume = reinterpret_cast<QueueResumeFn>(Detour(address::queueResume, reinterpret_cast<void*>(&QueueResume), 10));
    originalPlayMovie = reinterpret_cast<PlayMovieFn>(Detour(address::playMovie, reinterpret_cast<void*>(&PlayMovie), 6));
    supported = originalGuiInput && originalMenuInput && originalQueueResume && originalPlayMovie && pad::Install();
    if (!supported) Log("Hook installation failed; mod disabled.");
}

u32 Level() { return Read(Read(address::scene) + 0x230); }
}

void Log(const char* format, ...) {
    char path[MAX_PATH];
    _snprintf_s(path, _TRUNCATE, "%sLHP-DebugMenu.log", folder);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "ab") || !f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%02u:%02u:%02u ", t.wHour, t.wMinute, t.wSecond);
    va_list args;
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputs("\r\n", f);
    fclose(f);
}

void Init(const char* gameFolder) {
    strcpy_s(folder, gameFolder);
    _snprintf_s(settingsPath, _TRUNCATE, "%sLHP-DebugMenu.ini", folder);
    skipCutscenes = GetPrivateProfileIntA("Skip", "Cutscenes", 0, settingsPath) != 0;
    skipVideos = GetPrivateProfileIntA("Skip", "Videos", 0, settingsPath) != 0;
    mcpEnabled = GetPrivateProfileIntA("Mcp", "Enabled", 0, settingsPath) != 0;
}

void Update() {
    if (!checked) { checked = true; Validate(); }
    // The game resets these when it loads a level, so they are set again every frame.
    if (supported && skipCutscenes) {
        Write<unsigned char>(address::skipAllowed, 1);
        Write<unsigned char>(address::skipForced, 1);
    }
}

bool Supported() { return supported; }
bool LevelActive() {
    int state = Read<int>(address::frontend + 0x78);
    return supported && Read(address::framework) && (state == 11 || state == 12) && Level();
}
bool OnTitle() { return Read<short>(Level() + 0x94, -1) == 57; }
bool Paused() { return LevelActive() && !OnTitle() && Read<int>(Read(address::framework) + 0x148C) > 0; }

bool LoadLevel(const char* name) {
    if (!LevelActive() || (OnTitle() && !Read(address::menu))) return false;
    using ResolveFn = void*(__cdecl*)(const char*, int*);
    int index = -1;
    void* level = Function<ResolveFn>(address::resolveLevel)(name, &index);
    if (!level || index < 0) { Log("Unknown level: %s", name); return false; }
    short id = *reinterpret_cast<short*>(static_cast<unsigned char*>(level) + 0x94);
    if (id < 0 || id >= Read<int>(address::levelCount)) return false;
    u32 menu = Read(address::menu), framework = Read(address::framework);
    bool fromTitle = OnTitle();
    blocked = false;
    if (fromTitle) {
        // The same as "New game, continue without saving". It sets up the players, so the
        // level can be played, and requests the first chapter, which is replaced below.
        using StartFn = void(__thiscall*)(void*);
        Function<StartFn>(address::startUnsaved)(reinterpret_cast<void*>(menu));
    }
    // The same pending-level request as the in-game GoToNewLevel script command.
    using RequestFn = void(__thiscall*)(void*, int, int);
    Function<RequestFn>(address::requestLevel)(reinterpret_cast<void*>(address::levelRequest), id, 0);
    Log("Requested %s, id=%d%s.", name, id, fromTitle ? ", new unsaved game" : "");
    if (!fromTitle && menu && Read<unsigned char>(framework + 0x31FC)) {
        using CloseFn = void(__thiscall*)(void*);
        Function<CloseFn>(address::closeMenu)(reinterpret_cast<void*>(menu));
    }
    if (Read<int>(framework + 0x148C) > 0) {
        using ResumeFn = void(__stdcall*)(int, int);
        Function<ResumeFn>(address::resume)(1, 1);
    }
    return true;
}

bool NewGame() {
    u32 menu = Read(address::menu);
    if (!LevelActive() || !OnTitle() || !menu) return false;
    blocked = false;
    using NewGameFn = void(__thiscall*)(void*);
    Function<NewGameFn>(address::newGame)(reinterpret_cast<void*>(menu + 0xE8));
    Log("New game requested.");
    return true;
}

void Pause() {
    if (!LevelActive() || OnTitle() || Paused()) return;
    // The same queued pause as pressing the pause key.
    using PauseFn = void(__thiscall*)(void*, int, int);
    Function<PauseFn>(address::pause)(reinterpret_cast<void*>(address::frontend), 0, 1);
}

std::vector<std::string> LevelNames() {
    std::vector<std::string> names;
    int count = Read<int>(address::levelCount);
    u32 table = Read(address::levelTable);
    if (!supported || count < 1 || count > 1000 || !Readable(table, count * 0x198)) return names;
    for (int i = 0; i < count; ++i) {
        const char* name = reinterpret_cast<const char*>(table + i * 0x198 + 4);
        std::size_t length = strnlen_s(name, 76);
        if (length > 0 && length < 76) names.emplace_back(name, length);
    }
    return names;
}

std::string LevelName() {
    if (!LevelActive()) return {};
    int id = Read<short>(Level() + 0x94, -1);
    u32 table = Read(address::levelTable);
    if (id < 0 || id >= Read<int>(address::levelCount) || !Readable(table + id * 0x198, 0x198)) return {};
    const char* name = reinterpret_cast<const char*>(table + id * 0x198 + 4);
    return std::string(name, strnlen_s(name, 76));
}
int MenuPage() {
    u32 menu = Read(address::menu);
    return supported && menu ? Read<int>(menu + 0x3D8) : 0;
}
unsigned long long Studs() {
    u32 save = Read(address::saveData);
    return supported && save ? Read<std::uint64_t>(save + address::studsOffset) : 0;
}

bool McpEnabled() { return mcpEnabled; }
void SetMcpEnabled(bool on) {
    mcpEnabled = on;
    if (!on) pad::ReleaseAll();
    WritePrivateProfileStringA("Mcp", "Enabled", on ? "1" : "0", settingsPath);
}

bool SkipCutscenes() { return skipCutscenes; }
bool SkipVideos() { return skipVideos; }
void SetSkipCutscenes(bool on) {
    skipCutscenes = on;
    if (supported && !on) {
        Write<unsigned char>(address::skipAllowed, 0);
        Write<unsigned char>(address::skipForced, 0);
    }
    WritePrivateProfileStringA("Skip", "Cutscenes", on ? "1" : "0", settingsPath);
}
void SetSkipVideos(bool on) {
    skipVideos = on;
    WritePrivateProfileStringA("Skip", "Videos", on ? "1" : "0", settingsPath);
}

std::vector<Cheat> Cheats() {
    std::vector<Cheat> cheats;
    u32 table = Read(address::cheatTable);
    int count = Read<int>(address::cheatCount);
    if (!supported || count < 1 || count > 64 || !Readable(table, count * 0x14)) return cheats;
    for (int i = 0; i < count; ++i) {
        u32 entry = table + i * 0x14;
        u32 name = Read(Read(entry));
        if (!Readable(name, 1)) return {};
        cheats.push_back({reinterpret_cast<const char*>(name), Read<unsigned char>(entry + 0x12) != 0});
    }
    return cheats;
}
void SetCheat(int index, bool on) {
    if (index < 0 || index >= static_cast<int>(Cheats().size())) return;
    using SetCheatFn = int(__cdecl*)(u32, int);
    Function<SetCheatFn>(address::setCheat)(Read(Read(address::cheatTable) + index * 0x14), on ? 1 : 0);
}

void AddStuds(unsigned amount) {
    u32 save = Read(address::saveData);
    if (!supported || !save) return;
    std::uint64_t studs = Read<std::uint64_t>(save + address::studsOffset);
    Write<std::uint64_t>(save + address::studsOffset, studs + amount);
    Log("Added %u studs.", amount);
}
int UnlockExtras() {
    int count = static_cast<int>(Cheats().size());
    using BuyFn = void(__cdecl*)(int, int);
    for (int i = 0; i < count; ++i) Function<BuyFn>(address::buyExtra)(i, 1);
    Log("Unlocked %d extras.", count);
    return count;
}
int UnlockCharacters() {
    int count = Read<int>(address::characterCount), unlocked = 0;
    if (!supported || !Read(address::characterState) || count > 4096) return 0;
    using UnlockFn = int(__cdecl*)(int, int, int);
    // The game itself ignores ids that are not collectable or already owned.
    for (int id = 1; id < count; ++id)
        if (Function<UnlockFn>(address::unlockCharacter)(id, -1, 0) & 0xFF) ++unlocked;
    Log("Unlocked %d characters.", unlocked);
    return unlocked;
}
int UnlockSpells() {
    u32 mask = Read(address::spellMask);
    if (!supported || !Readable(mask, 8)) return 0;
    std::uint64_t spells = Read<std::uint64_t>(mask);
    int unlocked = 0;
    for (int i = 0; i < 44; ++i) {
        bool soldInShop = Read<unsigned char>(address::spellTable + i * 0x28 + 7) != 0;
        if (soldInShop && !(spells & (1ull << i))) { spells |= 1ull << i; ++unlocked; }
    }
    Write<std::uint64_t>(mask, spells);
    Log("Unlocked %d spells.", unlocked);
    return unlocked;
}
int UnlockGoldBricks() {
    u32 save = Read(address::saveData);
    int count = Read<int>(address::goldCodeCount), redeemed = 0;
    if (!supported || !save || count < 0 || count > 32) return 0;
    u32 bits = Read(save + address::goldCodesOffset);
    for (int i = 0; i < count; ++i)
        if (!(bits & (1u << i))) { bits |= 1u << i; ++redeemed; }
    Write<u32>(save + address::goldCodesOffset, bits);
    Log("Redeemed %d gold brick codes.", redeemed);
    return redeemed;
}

void BlockInput(bool block) { blocked = block; }
}
