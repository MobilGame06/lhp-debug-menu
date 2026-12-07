// Local control interface for the MCP server (mcp/server.mjs), a named pipe.
#pragma once
#include <d3d9.h>

namespace bridge {
void SetWindow(HWND window);
// Starts the pipe when enabled and runs the pending request. Call once per frame.
void Update();
// Answers a pending screenshot request. Call after everything has been drawn.
void Capture(IDirect3DDevice9* device);
}
