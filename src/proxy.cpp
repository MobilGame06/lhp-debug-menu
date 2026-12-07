// d3d9.dll proxy: forwards to the system library and hooks the device the game creates.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>
#include <cstring>
#include "bridge.h"
#include "game.h"
#include "menu.h"
#include "render.h"

namespace {
HMODULE realD3D;
HWND gameWindow;
WNDPROC previousWndProc;
using Create9Fn=IDirect3D9*(WINAPI*)(UINT);
using CreateDeviceFn=HRESULT(STDMETHODCALLTYPE*)(IDirect3D9*,UINT,D3DDEVTYPE,HWND,DWORD,D3DPRESENT_PARAMETERS*,IDirect3DDevice9**);
using PresentFn=HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,const RECT*,const RECT*,HWND,const RGNDATA*);
using ResetFn=HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*);
CreateDeviceFn createDevice;
PresentFn originalPresent;
ResetFn originalReset;

void* Patch(void** slot,void* replacement) {
    DWORD old; if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old)) return nullptr;
    void* previous=InterlockedExchangePointer(slot,replacement);
    DWORD ignored;VirtualProtect(slot,sizeof(void*),old,&ignored);return previous;
}
LRESULT CALLBACK WindowProc(HWND window,UINT message,WPARAM wp,LPARAM lp) {
    if(menu::HandleMessage(window,message,wp,lp)) return 0;
    return CallWindowProcW(previousWndProc,window,message,wp,lp);
}
HRESULT STDMETHODCALLTYPE Present(IDirect3DDevice9* device,const RECT* source,const RECT* destination,HWND overrideWindow,const RGNDATA* dirty) {
    game::Update();
    bridge::Update();
    menu::Update();
    render::Draw(device);
    bridge::Capture(device);
    return originalPresent(device,source,destination,overrideWindow,dirty);
}
HRESULT STDMETHODCALLTYPE Reset(IDirect3DDevice9* device,D3DPRESENT_PARAMETERS* parameters) {
    render::Lost();return originalReset(device,parameters);
}
HRESULT STDMETHODCALLTYPE CreateDevice(IDirect3D9* object,UINT adapter,D3DDEVTYPE type,HWND window,DWORD flags,D3DPRESENT_PARAMETERS* parameters,IDirect3DDevice9** output) {
    HRESULT hr=createDevice(object,adapter,type,window,flags,parameters,output);
    if(SUCCEEDED(hr) && output && *output) {
        auto table=*reinterpret_cast<void***>(*output);
        if(table[17]!=reinterpret_cast<void*>(&Present))originalPresent=reinterpret_cast<PresentFn>(Patch(&table[17],reinterpret_cast<void*>(&Present)));
        if(table[16]!=reinterpret_cast<void*>(&Reset))originalReset=reinterpret_cast<ResetFn>(Patch(&table[16],reinterpret_cast<void*>(&Reset)));
        gameWindow=parameters->hDeviceWindow?parameters->hDeviceWindow:window;
        if(!previousWndProc)previousWndProc=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(gameWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(&WindowProc)));
        render::Init(*output);render::SetWindow(gameWindow);bridge::SetWindow(gameWindow);game::Log("D3D9 overlay attached, %ux%u, windowed=%d.",parameters->BackBufferWidth,parameters->BackBufferHeight,parameters->Windowed);
    }return hr;
}
bool LoadReal() {
    if(realD3D)return true;wchar_t path[MAX_PATH];GetSystemDirectoryW(path,MAX_PATH);wcscat_s(path,L"\\d3d9.dll");
    realD3D=LoadLibraryW(path);return realD3D!=nullptr;
}
}
extern "C" IDirect3D9* WINAPI Direct3DCreate9(UINT version) {
    if(!LoadReal())return nullptr;
    auto function=reinterpret_cast<Create9Fn>(GetProcAddress(realD3D,"Direct3DCreate9"));
    if(!function)return nullptr;IDirect3D9* object=function(version);
    if(object) {auto table=*reinterpret_cast<void***>(object);if(table[16]!=reinterpret_cast<void*>(&CreateDevice))createDevice=reinterpret_cast<CreateDeviceFn>(Patch(&table[16],reinterpret_cast<void*>(&CreateDevice)));}
    return object;
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH) {DisableThreadLibraryCalls(instance);char folder[MAX_PATH]={};GetModuleFileNameA(instance,folder,MAX_PATH);char* end=strrchr(folder,'\\');if(end)end[1]=0;game::Init(folder);}
    return TRUE;
}
