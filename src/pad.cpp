#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <xinput.h>
#include "pad.h"

namespace pad {
namespace {
// Import address table entries of XInputGetState and XInputGetCapabilities in the game.
constexpr unsigned getStateImport = 0x10DED30, getCapabilitiesImport = 0x10DED34;
constexpr unsigned connectDelay = 700;
using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using GetCapabilitiesFn = DWORD(WINAPI*)(DWORD, DWORD, XINPUT_CAPABILITIES*);
GetStateFn originalGetState;
GetCapabilitiesFn originalGetCapabilities;

struct Controller { Input input; DWORD from, until, packet; int polls; bool connected, held; };
Controller controllers[playerCount] = {};
SRWLOCK lock = SRWLOCK_INIT;

DWORD WINAPI GetState(DWORD index, XINPUT_STATE* state) {
    DWORD result = originalGetState(index, state);
    if (index >= playerCount || !state) return result;
    AcquireSRWLockExclusive(&lock);
    Controller& c = controllers[index];
    if (c.connected) {
        if (result != ERROR_SUCCESS) *state = {};
        // Even a very short press has to be seen by the game at least twice.
        if (c.held && static_cast<LONG>(GetTickCount() - c.until) >= 0 && c.polls >= 2) {
            c.held = false;
            c.input = {};
            ++c.packet;
        }
        if (c.held && static_cast<LONG>(GetTickCount() - c.from) >= 0) {
            if (!c.polls) ++c.packet;
            ++c.polls;
            XINPUT_GAMEPAD& g = state->Gamepad;
            g.wButtons |= c.input.buttons;
            if (c.input.leftTrigger) g.bLeftTrigger = c.input.leftTrigger;
            if (c.input.rightTrigger) g.bRightTrigger = c.input.rightTrigger;
            if (c.input.leftX || c.input.leftY) { g.sThumbLX = c.input.leftX; g.sThumbLY = c.input.leftY; }
            if (c.input.rightX || c.input.rightY) { g.sThumbRX = c.input.rightX; g.sThumbRY = c.input.rightY; }
        }
        state->dwPacketNumber += c.packet;
        result = ERROR_SUCCESS;
    }
    ReleaseSRWLockExclusive(&lock);
    return result;
}

DWORD WINAPI GetCapabilities(DWORD index, DWORD flags, XINPUT_CAPABILITIES* capabilities) {
    DWORD result = originalGetCapabilities(index, flags, capabilities);
    if (result == ERROR_SUCCESS || index >= playerCount || !capabilities) return result;
    AcquireSRWLockShared(&lock);
    bool connected = controllers[index].connected;
    ReleaseSRWLockShared(&lock);
    if (!connected) return result;
    *capabilities = {};
    capabilities->Type = XINPUT_DEVTYPE_GAMEPAD;
    capabilities->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
    capabilities->Gamepad = {0xF3FF, 255, 255, 32767, 32767, 32767, 32767};
    return ERROR_SUCCESS;
}

template<typename Fn> bool Redirect(unsigned slot, Fn replacement, Fn& original) {
    auto entry = reinterpret_cast<Fn*>(slot);
    DWORD old;
    if (!VirtualProtect(entry, sizeof(Fn), PAGE_READWRITE, &old)) return false;
    original = *entry;
    *entry = replacement;
    DWORD ignored;
    VirtualProtect(entry, sizeof(Fn), old, &ignored);
    return original != nullptr;
}
}

bool Install() {
    return Redirect<GetStateFn>(getStateImport, GetState, originalGetState) &&
        Redirect<GetCapabilitiesFn>(getCapabilitiesImport, GetCapabilities, originalGetCapabilities);
}

unsigned Hold(int player, const Input& input, unsigned milliseconds) {
    if (player < 0 || player >= playerCount) return 0;
    AcquireSRWLockExclusive(&lock);
    Controller& c = controllers[player];
    unsigned delay = c.connected ? 0 : connectDelay;
    c.input = input;
    c.from = GetTickCount() + delay;
    c.until = c.from + milliseconds;
    c.polls = 0;
    c.connected = c.held = true;
    ++c.packet;
    ReleaseSRWLockExclusive(&lock);
    return delay;
}

void ReleaseAll() {
    AcquireSRWLockExclusive(&lock);
    for (auto& c : controllers) {
        c.input = {};
        c.held = false;
        ++c.packet;
    }
    ReleaseSRWLockExclusive(&lock);
}
}
