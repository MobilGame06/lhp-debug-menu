// Direct3D 9 drawing of the menu.
#pragma once
#include <windows.h>
#include <d3d9.h>

namespace render {
void Init(IDirect3DDevice9* device);
void SetWindow(HWND window);
void Lost();
void Draw(IDirect3DDevice9* device);
}
