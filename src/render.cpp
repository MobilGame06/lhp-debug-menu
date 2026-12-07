#define NOMINMAX
#include "render.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>
#include "menu.h"

namespace render {
namespace {
using menu::Rect;
struct Vertex { float x, y, z, rhw; DWORD color; float u, v; };
struct Glyph { float u0, v0, u1, v1, width; };
unsigned screenWidth = 1, screenHeight = 1;
HWND pointerWindow = nullptr;
IDirect3DTexture9* atlas = nullptr;
Glyph glyphs[224] = {};
constexpr int atlasWidth = 1024, atlasHeight = 512, cellWidth = 46, cellHeight = 34, columns = 22;
const DWORD background = D3DCOLOR_ARGB(248, 17, 23, 36), white = D3DCOLOR_ARGB(255, 236, 239, 245);
const DWORD muted = D3DCOLOR_ARGB(255, 174, 186, 204), accent = D3DCOLOR_ARGB(255, 53, 124, 177);
const DWORD disabled = D3DCOLOR_ARGB(255, 126, 136, 154), warning = D3DCOLOR_ARGB(255, 255, 173, 154);

unsigned Character(wchar_t c) {
    if (c == 0x2013 || c == 0x2014) c = L'-';
    if (c == 0x2026) c = L'.';
    return c >= 32 && c <= 255 ? unsigned(c)-32 : unsigned(L'?')-32;
}
bool CreateAtlas(IDirect3DDevice9* device) {
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = atlasWidth;
    info.bmiHeader.biHeight = -atlasHeight; info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    HFONT font = CreateFontW(-22, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    if (!bitmap || !font || !pixels) { if (bitmap) DeleteObject(bitmap); if (font) DeleteObject(font); DeleteDC(dc); return false; }
    HGDIOBJ previousBitmap = SelectObject(dc, bitmap), previousFont = SelectObject(dc, font);
    std::memset(pixels, 0, atlasWidth*atlasHeight*4);
    SetTextColor(dc, RGB(255,255,255)); SetBkColor(dc, RGB(0,0,0)); SetBkMode(dc, TRANSPARENT);
    for (unsigned i = 0; i < 224; ++i) {
        wchar_t c = wchar_t(i+32); SIZE size = {};
        GetTextExtentPoint32W(dc, &c, 1, &size);
        int x = int(i % columns)*cellWidth+2, y = int(i / columns)*cellHeight+2;
        TextOutW(dc, x, y, &c, 1);
        glyphs[i] = {float(x)/atlasWidth, float(y)/atlasHeight, float(x+std::min<LONG>(size.cx,cellWidth-4))/atlasWidth,
            float(y+28)/atlasHeight, float(std::min<LONG>(size.cx,cellWidth-4))};
    }
    GdiFlush();
    IDirect3DTexture9* texture = nullptr;
    HRESULT result = device->CreateTexture(atlasWidth, atlasHeight, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr);
    if (SUCCEEDED(result)) {
        D3DLOCKED_RECT locked = {};
        result = texture->LockRect(0, &locked, nullptr, 0);
        if (SUCCEEDED(result)) {
            const DWORD* source = static_cast<const DWORD*>(pixels);
            for (int y = 0; y < atlasHeight; ++y) {
                DWORD* target = reinterpret_cast<DWORD*>(static_cast<unsigned char*>(locked.pBits)+y*locked.Pitch);
                for (int x = 0; x < atlasWidth; ++x) {
                    DWORD pixel = source[y*atlasWidth+x]; unsigned alpha = std::max({pixel&255u,(pixel>>8)&255u,(pixel>>16)&255u});
                    target[x] = (alpha<<24)|0x00FFFFFF;
                }
            }
            texture->UnlockRect(0);
        }
        if (FAILED(result)) { texture->Release(); texture = nullptr; }
    }
    SelectObject(dc, previousFont); SelectObject(dc, previousBitmap);
    DeleteObject(font); DeleteObject(bitmap); DeleteDC(dc);
    atlas = texture;
    return atlas != nullptr;
}
void Quad(std::vector<Vertex>& vertices, Rect r, DWORD color, float u0=0, float v0=0, float u1=1, float v1=1) {
    Vertex a = {r.x-.5f,r.y-.5f,0,1,color,u0,v0}, b = {r.x+r.w-.5f,r.y-.5f,0,1,color,u1,v0};
    Vertex c = {r.x+r.w-.5f,r.y+r.h-.5f,0,1,color,u1,v1}, d = {r.x-.5f,r.y+r.h-.5f,0,1,color,u0,v1};
    vertices.insert(vertices.end(), {a,b,c,a,c,d});
}
void Fill(IDirect3DDevice9* device, Rect rect, DWORD color) {
    std::vector<Vertex> vertices; vertices.reserve(6); Quad(vertices, rect, color);
    device->SetTexture(0, nullptr); device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG2);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG2);
    device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,2,vertices.data(),sizeof(Vertex));
}
void Pointer(IDirect3DDevice9* device, const D3DVIEWPORT9& viewport, float scale) {
    POINT point={}; RECT client={};
    if (!pointerWindow || !GetCursorPos(&point) || !ScreenToClient(pointerWindow,&point) || !GetClientRect(pointerWindow,&client)) return;
    float s=std::min({std::max(.65f,scale),float(viewport.Width-1)/18.f,float(viewport.Height-1)/28.f});
    float x=float(point.x)*screenWidth/std::max<LONG>(1,client.right-client.left);
    float y=float(point.y)*screenHeight/std::max<LONG>(1,client.bottom-client.top);
    x=std::clamp(x,float(viewport.X),float(viewport.X+viewport.Width)-18*s-1);
    y=std::clamp(y,float(viewport.Y),float(viewport.Y+viewport.Height)-28*s-1);
    std::vector<Vertex> vertices; vertices.reserve(18);
    auto triangle=[&](float ax,float ay,float bx,float by,float cx,float cy,DWORD color) {
        vertices.push_back({x+ax*s-.5f,y+ay*s-.5f,0,1,color,0,0});
        vertices.push_back({x+bx*s-.5f,y+by*s-.5f,0,1,color,0,0});
        vertices.push_back({x+cx*s-.5f,y+cy*s-.5f,0,1,color,0,0});
    };
    DWORD edge=D3DCOLOR_ARGB(255,5,9,15);
    triangle(0,0,0,25,18,18,edge);
    triangle(5,17,10,28,15,26,edge); triangle(5,17,15,26,10,15,edge);
    triangle(2,5,2,21,14,17,white);
    triangle(7,18,11,25,12,24,white); triangle(7,18,12,24,9,17,white);
    device->SetTexture(0,nullptr); device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG2);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG2);
    device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,6,vertices.data(),sizeof(Vertex));
}
float Width(const std::wstring& text, float scale) { float width=0; for (wchar_t c : text) width += glyphs[Character(c)].width*scale; return width; }
std::wstring Fit(std::wstring text, float width, float scale) {
    if (Width(text,scale) <= width) return text;
    while (!text.empty() && Width(text+L"...",scale) > width) text.pop_back();
    return text+L"...";
}
void Text(IDirect3DDevice9* device, float x, float y, const std::wstring& text, DWORD color, float scale) {
    std::vector<Vertex> vertices; vertices.reserve(text.size()*6);
    for (wchar_t c : text) {
        const Glyph& g = glyphs[Character(c)];
        Quad(vertices,{x,y,g.width*scale,28*scale},color,g.u0,g.v0,g.u1,g.v1); x += g.width*scale;
    }
    if (vertices.empty()) return;
    device->SetTexture(0,atlas); device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_MODULATE);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_MODULATE);
    device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,UINT(vertices.size()/3),vertices.data(),sizeof(Vertex));
}
void Button(IDirect3DDevice9* device, float scale, Rect rect, const wchar_t* label, bool active=false, bool enabled=true) {
    Fill(device,rect,active?accent:enabled?D3DCOLOR_ARGB(255,44,56,76):D3DCOLOR_ARGB(255,30,37,50));
    float s=scale*.80f;
    std::wstring text=Fit(label,rect.w-12*scale,s);
    Text(device,rect.x+(rect.w-Width(text,s))*.5f,rect.y+(rect.h-28*s)*.5f,text,enabled?white:muted,s);
}
void Setup(IDirect3DDevice9* device) {
    device->SetVertexShader(nullptr); device->SetPixelShader(nullptr); device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE); device->SetTextureStageState(0,D3DTSS_COLORARG2,D3DTA_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE); device->SetTextureStageState(0,D3DTSS_ALPHAARG2,D3DTA_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0); device->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);
    device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE); device->SetTextureStageState(1,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
    device->SetRenderState(D3DRS_ZENABLE,FALSE); device->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    device->SetRenderState(D3DRS_LIGHTING,FALSE); device->SetRenderState(D3DRS_FOGENABLE,FALSE);
    device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE); device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    device->SetRenderState(D3DRS_FILLMODE,D3DFILL_SOLID); device->SetRenderState(D3DRS_CLIPPLANEENABLE,0);
    device->SetRenderState(D3DRS_STENCILENABLE,FALSE); device->SetRenderState(D3DRS_CLIPPING,FALSE);
    device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS,FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE); device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA); device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE); device->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,15); device->SetRenderState(D3DRS_SHADEMODE,D3DSHADE_GOURAUD);
    device->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR); device->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
    device->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_NONE); device->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
    device->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP); device->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE);
    device->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);
}

void Panel(IDirect3DDevice9* device, const D3DVIEWPORT9& viewport, const menu::View& view) {
    const menu::Layout& layout = view.layout;
    const Rect p = layout.panel;
    const float s = layout.scale;
    Fill(device,{float(viewport.X),float(viewport.Y),float(viewport.Width),float(viewport.Height)},D3DCOLOR_ARGB(175,0,0,0));
    Fill(device,{p.x-2*s,p.y-2*s,p.w+4*s,p.h+4*s},accent);
    Fill(device,p,background);
    Text(device,p.x+22*s,p.y+16*s,L"LHP Debug Menu",white,s*1.10f);
    Text(device,p.x+640*s,p.y+22*s,L"F6: open/close    Esc: back",muted,s*.76f);
    for (int i=0;i<menu::pageCount;++i) Button(device,s,layout.pages[i],menu::pageNames[i],i==view.page);
    if (view.showGroups)
        for (int i=0;i<menu::groupCount;++i) Button(device,s,layout.groups[i],menu::groupNames[i],i==view.group);
    Text(device,p.x+23*s,layout.list.y-30*s,view.caption,view.page==3?warning:muted,s*.82f);
    Fill(device,layout.list,D3DCOLOR_ARGB(255,11,17,27));
    const int count=int(view.rows.size());
    for (int row=0;row<layout.visible && view.scroll+row<count;++row) {
        const int index=view.scroll+row;
        const menu::Row& item=view.rows[index];
        Rect r={layout.list.x,layout.list.y+row*layout.rowHeight,layout.list.w,layout.rowHeight};
        if (index==view.selected) Fill(device,r,item.enabled?accent:D3DCOLOR_ARGB(255,52,63,84));
        else if (index==view.hover) Fill(device,r,D3DCOLOR_ARGB(255,40,53,75));
        float x=r.x+13*s;
        if (item.check!=menu::Check::None) {
            Fill(device,{x,r.y+6*s,20*s,20*s},D3DCOLOR_ARGB(255,54,67,87));
            if (item.check==menu::Check::On) Fill(device,{x+4*s,r.y+10*s,12*s,12*s},D3DCOLOR_ARGB(255,122,214,144));
            x+=32*s;
        }
        Text(device,x,r.y+3*s,Fit(item.label,r.w-70*s,s*.89f),item.enabled?white:disabled,s*.89f);
    }
    if (!count) Text(device,layout.list.x+14*s,layout.list.y+12*s,L"Nothing available yet.",muted,s*.86f);
    if (count>layout.visible) {
        Rect track={layout.list.x+layout.list.w-7*s,layout.list.y,7*s,layout.list.h};
        Fill(device,track,D3DCOLOR_ARGB(255,39,49,65));
        float thumb=track.h*layout.visible/float(count);
        float position=(track.h-thumb)*view.scroll/float(count-layout.visible);
        Fill(device,{track.x,track.y+position,track.w,thumb},muted);
    }
    if (!view.status.empty())
        Text(device,p.x+23*s,p.y+540*s,Fit(view.status,876*s,s*.82f),view.statusIsError?warning:white,s*.82f);
    Text(device,p.x+23*s,p.y+562*s,view.showGroups?
        L"Up/Down: select    Left/Right: group    Tab: page    Space: intro    Enter: start":
        L"Up/Down: select    Left/Right or Tab: page    Enter or Space: select",muted,s*.76f);
    if (view.showIntro) {
        Fill(device,{layout.intro.x,layout.intro.y+8*s,20*s,20*s},D3DCOLOR_ARGB(255,54,67,87));
        if (view.intro) Fill(device,{layout.intro.x+4*s,layout.intro.y+12*s,12*s,12*s},D3DCOLOR_ARGB(255,122,214,144));
        Text(device,layout.intro.x+31*s,layout.intro.y+5*s,L"Include level intro",white,s*.90f);
    }
    bool usable=view.selected<count && view.rows[view.selected].enabled;
    Button(device,s,layout.back,L"Close [Esc]");
    Button(device,s,layout.action,view.actionLabel.c_str(),usable,usable);
    Pointer(device,viewport,s);
}
}

void Init(IDirect3DDevice9* device) {
    if (device && !atlas) CreateAtlas(device);
}
void SetWindow(HWND window) { pointerWindow = window; }
void Lost() { if (atlas) { atlas->Release(); atlas = nullptr; } }

void Draw(IDirect3DDevice9* device) {
    D3DVIEWPORT9 viewport={};
    if (!device || FAILED(device->GetViewport(&viewport)) || !viewport.Width || !viewport.Height) return;
    IDirect3DSurface9* buffer=nullptr;
    screenWidth=viewport.X+viewport.Width; screenHeight=viewport.Y+viewport.Height;
    if (SUCCEEDED(device->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&buffer))) {
        D3DSURFACE_DESC desc={};
        if (SUCCEEDED(buffer->GetDesc(&desc))) { screenWidth=desc.Width; screenHeight=desc.Height; }
        buffer->Release();
    }
    menu::SetScreen(float(screenWidth),float(screenHeight),
        {float(viewport.X),float(viewport.Y),float(viewport.Width),float(viewport.Height)});
    const menu::View view=menu::Snapshot();
    if (!view.open && !view.hint) return;
    if (!atlas && !CreateAtlas(device)) return;
    IDirect3DStateBlock9* saved=nullptr;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL,&saved))) return;
    if (FAILED(saved->Capture())) { saved->Release(); return; }
    // DrawPrimitiveUP also clears stream 0; preserve it explicitly for drivers with incomplete state blocks.
    IDirect3DVertexBuffer9* stream=nullptr; UINT offset=0,stride=0;
    device->GetStreamSource(0,&stream,&offset,&stride);
    if (SUCCEEDED(device->BeginScene())) {
        Setup(device);
        if (view.open) Panel(device,viewport,view);
        else Button(device,view.layout.scale,view.layout.openButton,L"Debug menu [F6]",true);
        device->EndScene();
    }
    saved->Apply();
    if (stream) { device->SetStreamSource(0,stream,offset,stride); stream->Release(); }
    saved->Release();
}
}
