// Protocol: one request per line, fields separated by tabs. One JSON object per line as answer.
// Requests arrive on a pipe thread and are executed on the game thread.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>
#include "bridge.h"
#include "destinations.h"
#include "game.h"
#include "menu.h"
#include "pad.h"

namespace bridge {
namespace {
const wchar_t* const pipeName = L"\\\\.\\pipe\\lhp-debug-menu";

SRWLOCK lock = SRWLOCK_INIT;
CONDITION_VARIABLE answered = CONDITION_VARIABLE_INIT;
std::string request, response;
bool pending = false, done = false, capture = false;
unsigned serial = 0;   // identifies the pending request
HWND gameWindow;

std::string Quote(const std::string& text) {
    std::string out = "\"";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
        else if (c < 0x20) out += ' ';
        else out += static_cast<char>(c);
    }
    return out + '"';
}
std::string Utf8(const std::wstring& text) {
    int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size, '\0');
    if (size) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &out[0], size, nullptr, nullptr);
    return out;
}
std::string Bool(bool value) { return value ? "true" : "false"; }
std::string Ok(const std::string& fields = "") { return "{\"ok\":true" + (fields.empty() ? "" : "," + fields) + "}"; }
std::string Error(const std::string& message) { return "{\"ok\":false,\"error\":" + Quote(message) + "}"; }

std::string State() {
    return Ok("\"supported\":" + Bool(game::Supported()) + ",\"levelRunning\":" + Bool(game::LevelActive()) +
        ",\"level\":" + Quote(game::LevelName()) + ",\"onTitle\":" + Bool(game::LevelActive() && game::OnTitle()) +
        ",\"paused\":" + Bool(game::Paused()) + ",\"gameMenuPage\":" + std::to_string(game::MenuPage()) +
        ",\"studs\":" + std::to_string(game::Studs()) + ",\"skipCutscenes\":" + Bool(game::SkipCutscenes()) +
        ",\"skipVideos\":" + Bool(game::SkipVideos()) + ",\"debugMenuOpen\":" + Bool(menu::IsOpen()));
}

std::string Levels() {
    std::string named, files;
    for (const auto& d : kDestinations) {
        named += named.empty() ? "{" : ",{";
        named += "\"title\":" + Quote(Utf8(d.title)) + ",\"category\":" + Quote(d.category) +
            ",\"year\":" + std::to_string(d.year) + ",\"intro\":" + Quote(d.startLevel) +
            ",\"gameplay\":" + Quote(d.gameplayLevel) + "}";
    }
    for (const auto& name : game::LevelNames()) files += (files.empty() ? "" : ",") + Quote(name);
    return Ok("\"destinations\":[" + named + "],\"files\":[" + files + "]");
}

std::string Cheats() {
    std::string list;
    for (const auto& cheat : game::Cheats()) {
        list += list.empty() ? "{" : ",{";
        list += "\"id\":" + Quote(cheat.id) + ",\"name\":" + Quote(Utf8(menu::CheatLabel(cheat.id))) +
            ",\"active\":" + Bool(cheat.active) + "}";
    }
    return Ok("\"cheats\":[" + list + "]");
}

std::string SetCheat(const std::string& id, bool on) {
    auto cheats = game::Cheats();
    bool found = false;
    for (int i = 0; i < static_cast<int>(cheats.size()); ++i)
        if (id == "all" || cheats[i].id == id) {
            found = true;
            if (cheats[i].active != on) game::SetCheat(i, on);
        }
    return found ? Cheats() : Error("Unknown cheat.");
}

std::string Unlock(const std::string& kind) {
    if (!game::LevelActive() || game::OnTitle()) return Error("Load or start a game first.");
    bool all = kind == "all";
    std::string counts;
    auto add = [&](const char* name, int count) {
        counts += (counts.empty() ? "\"" : ",\"") + std::string(name) + "\":" + std::to_string(count);
    };
    if (all || kind == "extras") add("extras", game::UnlockExtras());
    if (all || kind == "characters") add("characters", game::UnlockCharacters());
    if (all || kind == "spells") add("spells", game::UnlockSpells());
    if (all || kind == "gold_bricks") add("goldBricks", game::UnlockGoldBricks());
    return counts.empty() ? Error("Unknown unlock.") : Ok(counts);
}

std::string Execute(const std::vector<std::string>& f) {
    auto argument = [&](std::size_t i) { return i < f.size() ? f[i] : std::string(); };
    auto number = [&](std::size_t i, long low, long high) {
        return std::clamp(std::strtol(argument(i).c_str(), nullptr, 10), low, high);
    };
    const std::string command = argument(0);
    if (command == "state") return State();
    if (!game::Supported()) return Error("This game version is not supported.");
    if (command == "levels") return Levels();
    if (command == "load_level") {
        if (!game::LoadLevel(argument(1).c_str())) return Error("The level cannot be loaded right now or does not exist.");
        menu::Close();
        return Ok();
    }
    if (command == "new_game") {
        if (!game::NewGame()) return Error("New game is only available on the title screen and main menu.");
        menu::Close();
        return Ok();
    }
    if (command == "skip") {
        bool on = argument(2) == "1";
        if (argument(1) == "cutscenes") game::SetSkipCutscenes(on);
        else if (argument(1) == "videos") game::SetSkipVideos(on);
        else return Error("Unknown setting.");
        return State();
    }
    if (command == "cheats") return Cheats();
    if (command == "cheat") return SetCheat(argument(1), argument(2) == "1");
    if (command == "studs") {
        if (!game::LevelActive() || game::OnTitle()) return Error("Load or start a game first.");
        game::AddStuds(static_cast<unsigned>(number(1, 0, 1000000000)));
        return State();
    }
    if (command == "unlock") return Unlock(argument(1));
    if (command == "pause") {
        game::Pause();
        return Ok();
    }
    if (command == "debug_menu") {
        if (argument(1) == "open") menu::Open();
        else menu::Close();
        return Ok();
    }
    if (command == "input") {
        // input player buttons leftTrigger rightTrigger leftX leftY rightX rightY milliseconds
        menu::Close();
        pad::Input input = {};
        input.buttons = static_cast<unsigned short>(number(2, 0, 0xFFFF));
        input.leftTrigger = static_cast<unsigned char>(number(3, 0, 255));
        input.rightTrigger = static_cast<unsigned char>(number(4, 0, 255));
        input.leftX = static_cast<short>(number(5, -32767, 32767));
        input.leftY = static_cast<short>(number(6, -32767, 32767));
        input.rightX = static_cast<short>(number(7, -32767, 32767));
        input.rightY = static_cast<short>(number(8, -32767, 32767));
        unsigned delay = pad::Hold(static_cast<int>(number(1, 1, pad::playerCount)) - 1, input,
            static_cast<unsigned>(number(9, 0, 10000)));
        return Ok("\"delayMs\":" + std::to_string(delay));
    }
    if (command == "release") {
        pad::ReleaseAll();
        return Ok();
    }
    return Error("Unknown command.");
}

std::string Base64(const std::vector<unsigned char>& data) {
    static const char* const digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        std::size_t left = data.size() - i;
        unsigned v = data[i] << 16 | (left > 1 ? data[i + 1] << 8 : 0) | (left > 2 ? data[i + 2] : 0);
        out += digits[v >> 18 & 63];
        out += digits[v >> 12 & 63];
        out += left > 1 ? digits[v >> 6 & 63] : '=';
        out += left > 2 ? digits[v & 63] : '=';
    }
    return out;
}

// The back buffer, scaled down to at most 1280 pixels width, as RGB bytes.
std::string Screenshot(IDirect3DDevice9* device) {
    IDirect3DSurface9 *back = nullptr, *scaled = nullptr, *copy = nullptr;
    D3DSURFACE_DESC desc = {};
    std::string result = Error("Screenshot failed.");
    if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(back->GetDesc(&desc))) {
        UINT width = std::min(desc.Width, 1280u), height = std::max(1u, desc.Height * width / desc.Width);
        D3DLOCKED_RECT locked = {};
        if (SUCCEEDED(device->CreateRenderTarget(width, height, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &scaled, nullptr)) &&
            SUCCEEDED(device->StretchRect(back, nullptr, scaled, nullptr, D3DTEXF_LINEAR)) &&
            SUCCEEDED(device->CreateOffscreenPlainSurface(width, height, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
            SUCCEEDED(device->GetRenderTargetData(scaled, copy)) &&
            SUCCEEDED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY))) {
            std::vector<unsigned char> rgb;
            rgb.reserve(width * height * 3);
            for (UINT y = 0; y < height; ++y) {
                auto row = static_cast<const unsigned char*>(locked.pBits) + y * locked.Pitch;
                for (UINT x = 0; x < width; ++x) {
                    rgb.push_back(row[x * 4 + 2]);
                    rgb.push_back(row[x * 4 + 1]);
                    rgb.push_back(row[x * 4]);
                }
            }
            copy->UnlockRect();
            result = Ok("\"width\":" + std::to_string(width) + ",\"height\":" + std::to_string(height) +
                ",\"rgb\":\"" + Base64(rgb) + "\"");
        }
    }
    if (copy) copy->Release();
    if (scaled) scaled->Release();
    if (back) back->Release();
    return result;
}

// Handled on the pipe thread, because a minimized game does not render any frames.
std::string Focus() {
    if (!gameWindow) return Error("The game window is not known yet.");
    if (IsIconic(gameWindow)) ShowWindow(gameWindow, SW_RESTORE);
    SetForegroundWindow(gameWindow);
    return Ok("\"foreground\":" + Bool(GetForegroundWindow() == gameWindow));
}

// Hands one request to the game thread and waits for its answer.
std::string Ask(const std::string& line) {
    AcquireSRWLockExclusive(&lock);
    request = line;
    ++serial;
    pending = true;
    done = capture = false;
    std::string answer;
    DWORD deadline = GetTickCount() + 5000;
    while (!done) {
        LONG left = static_cast<LONG>(deadline - GetTickCount());
        if (left <= 0 || !SleepConditionVariableSRW(&answered, &lock, left, 0)) break;
    }
    answer = done ? response : Error("The game did not respond. It may be loading or minimized.");
    pending = capture = false;
    ReleaseSRWLockExclusive(&lock);
    return answer;
}

DWORD WINAPI Serve(void*) {
    HANDLE pipe = CreateNamedPipeW(pipeName, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 16, 4096, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        game::Log("Control pipe could not be created, error %lu.", GetLastError());
        return 0;
    }
    game::Log("Control pipe ready.");
    for (;;) {
        if (!ConnectNamedPipe(pipe, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) {
            DisconnectNamedPipe(pipe);
            Sleep(100);
            continue;
        }
        std::string line;
        char buffer[512];
        DWORD count = 0;
        while (line.find('\n') == std::string::npos && line.size() < 4096 &&
               ReadFile(pipe, buffer, sizeof(buffer), &count, nullptr) && count)
            line.append(buffer, count);
        std::size_t end = line.find('\n');
        if (end != std::string::npos) {
            std::string text = line.substr(0, end);
            std::string answer = (!game::McpEnabled() ? Error("Control through MCP is turned off.") :
                text == "focus" ? Focus() : Ask(text)) + "\n";
            DWORD written = 0;
            for (std::size_t sent = 0; sent < answer.size(); sent += written)
                if (!WriteFile(pipe, answer.data() + sent, static_cast<DWORD>(answer.size() - sent), &written, nullptr) || !written) break;
            FlushFileBuffers(pipe);
        }
        DisconnectNamedPipe(pipe);
    }
}

std::vector<std::string> Split(const std::string& line) {
    std::vector<std::string> fields(1);
    for (char c : line)
        if (c == '\t') fields.emplace_back();
        else if (c != '\r') fields.back() += c;
    return fields;
}
}

void SetWindow(HWND window) { gameWindow = window; }

void Update() {
    static bool started = false;
    if (!started && game::McpEnabled()) {
        started = true;
        HANDLE thread = CreateThread(nullptr, 0, Serve, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    }
    std::string line;
    unsigned current = 0;
    AcquireSRWLockExclusive(&lock);
    if (pending && !capture) {
        if (request.rfind("screenshot", 0) == 0) capture = true;
        else {
            line.swap(request);
            current = serial;
            pending = false;
        }
    }
    ReleaseSRWLockExclusive(&lock);
    if (line.empty()) return;
    // Executed without the lock: a game function may render a frame and call back into this.
    std::string result = Execute(Split(line));
    AcquireSRWLockExclusive(&lock);
    if (current == serial) {
        response = result;
        done = true;
        WakeAllConditionVariable(&answered);
    }
    ReleaseSRWLockExclusive(&lock);
}

void Capture(IDirect3DDevice9* device) {
    AcquireSRWLockExclusive(&lock);
    if (pending && capture) {
        response = Screenshot(device);
        pending = capture = false;
        done = true;
        WakeAllConditionVariable(&answered);
    }
    ReleaseSRWLockExclusive(&lock);
}
}
