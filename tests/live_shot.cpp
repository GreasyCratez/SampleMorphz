// live_shot.cpp - photographs of the real editor while a motion is recorded and played (Windows; from the SDK's desktop_snap).
//   build/live_shot <plugin.dll> <out-dir>, with MPC_PLUGIN_FOLDER set
//
// SPDX-License-Identifier: MIT

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <map>
#include <cmath>
#include "mpc_vst2_abi.h"

namespace gp = Gdiplus;
static int gAutomate = 0;

static VstIntPtr hostCb(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterAutomate) ++gAutomate;
    if (op == audioMasterSizeWindow) return 1;
    return 0;
}

static bool pngClsid(CLSID* clsid)
{
    UINT num = 0, size = 0;
    gp::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<char> buf(size);
    gp::ImageCodecInfo* info = reinterpret_cast<gp::ImageCodecInfo*>(buf.data());
    gp::GetImageEncoders(num, size, info);
    for (UINT j = 0; j < num; ++j)
        if (wcscmp(info[j].MimeType, L"image/png") == 0) { *clsid = info[j].Clsid; return true; }
    return false;
}

static std::wstring widen(const std::string& s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? (size_t)n : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(wcslen(w.c_str()));
    return w;
}

static void pump(int ms)
{
    DWORD end = GetTickCount() + (DWORD)ms;
    MSG m;
    while (GetTickCount() < end)
    {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        Sleep(5);
    }
}

// Renders the editor window into a new 32-bit bitmap (caller deletes).
static gp::Bitmap* grab(HWND child, int w, int h)
{
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    SendMessageW(child, WM_PRINTCLIENT, (WPARAM)mem, PRF_CLIENT);
    SelectObject(mem, old);
    gp::Bitmap* src = gp::Bitmap::FromHBITMAP(bmp, nullptr);
    gp::Bitmap* out = src ? src->Clone(0, 0, w, h, PixelFormat32bppARGB) : nullptr;
    delete src;
    DeleteObject(bmp); DeleteDC(mem); ReleaseDC(nullptr, screen);
    return out;
}

// Share of pixels (sampled on a grid, content area only) that differ from the top-left pixel.
static double inkRatio(gp::Bitmap* b, int w, int contentH)
{
    gp::Color bg, c;
    b->GetPixel(0, 0, &bg);
    int total = 0, ink = 0;
    for (int y = 0; y < contentH; y += 4)
        for (int x = 0; x < w; x += 4)
        {
            b->GetPixel(x, y, &c);
            ++total;
            int d = abs((int)c.GetR() - bg.GetR()) + abs((int)c.GetG() - bg.GetG()) + abs((int)c.GetB() - bg.GetB());
            if (d > 24) ++ink;
        }
    return total > 0 ? (double)ink / total : 0.0;
}

int main(int argc, char** argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: desktop_snap <plugin.dll> <out-dir>\n"); return 2; }
    const std::string out = argv[2];
    for (size_t i = 1; i <= out.size(); ++i)   // mkdir -p
        if (i == out.size() || out[i] == '/' || out[i] == '\\') CreateDirectoryW(widen(out.substr(0, i)).c_str(), nullptr);
    gp::GdiplusStartupInput gin;
    ULONG_PTR tok = 0;
    gp::GdiplusStartup(&tok, &gin, nullptr);
    CLSID png;
    if (!pngClsid(&png)) { std::printf("{\"error\":\"no PNG encoder\"}\n"); return 1; }

    HMODULE lib = LoadLibraryW(widen(argv[1]).c_str());
    if (!lib) { std::printf("{\"error\":\"LoadLibrary failed %lu\"}\n", GetLastError()); return 1; }
    typedef AEffect* (*MainFn)(audioMasterCallback);
    MainFn mainFn = (MainFn)GetProcAddress(lib, "VSTPluginMain");
    AEffect* e = mainFn ? mainFn(hostCb) : nullptr;
    if (!e) { std::printf("{\"error\":\"no VSTPluginMain or no effect\"}\n"); return 1; }
    e->dispatcher(e, effOpen, 0, 0, nullptr, 0);
    e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, 48000.0f);
    e->dispatcher(e, effSetBlockSize, 0, 256, nullptr, 0);
    e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0);

    const bool hasEditor = (e->flags & effFlagsHasEditor) != 0;
    ERect* r = nullptr;
    if (!hasEditor || !e->dispatcher(e, effEditGetRect, 0, 0, &r, 0) || !r)
    {
        std::printf("{\"editor\":0}\n");
        e->dispatcher(e, effClose, 0, 0, nullptr, 0);
        return 0;
    }
    const int w = r->right - r->left, h = r->bottom - r->top;
    const int contentH = (int)(h * 628.0 / 692.0);   // the tab bar (64 of 692) is not checked for ink

    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"mpcdesktopsnap";
    RegisterClassW(&wc);
    HWND top = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"snap", WS_POPUP, -6000, -6000, w, h,
                               nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(top, SW_SHOWNOACTIVATE);
    e->dispatcher(e, effEditOpen, 0, 0, top, 0);
    HWND child = GetWindow(top, GW_CHILD);
    if (!child) { std::printf("{\"editor\":1,\"error\":\"editor opened no window\"}\n"); return 1; }
    pump(250);

    const VstInt32 kTab = ('M' << 24) | ('P' << 16) | ('t' << 8) | 'b';
    std::map<std::string, int> id;
    for (int k = 0; k < e->numParams; ++k) { char b[256] = {}; e->dispatcher(e, effGetParamName, k, 0, b, 0); id[b] = k; }
    auto run = [&](double sec) {                                    // audio in real time, the window alive
        float l[256], q[256]; float* o[2] = { l, q };
        const DWORD t0 = GetTickCount(); double done = 0;
        while (done < sec) { e->processReplacing(e, o, o, 256); done += 256 / 48000.0; while (GetTickCount() - t0 < done * 1000) pump(1); } };
    auto set = [&](const char* n, float v) { e->setParameter(e, id.at(n), v); };
    auto press = [&](const char* n) { set(n, e->getParameter(e, id.at(n)) > .5f ? 0.f : 1.f); };
    auto text = [&](const char* n) { char b[256] = {}; e->dispatcher(e, effGetParamDisplay, id.at(n), 0, b, 0); return std::string(b); };
    auto shot = [&](const char* name, int tab) {
        e->dispatcher(e, effVendorSpecific, kTab, tab, nullptr, 0); run(.15);
        gp::Bitmap* b = grab(child, w, h); if (b) { b->Save(widen(out + "/" + name + ".png").c_str(), &png, nullptr); delete b; }
        std::printf("%s: %s, path %s\n", name, text("Motion Text").c_str(), text("Path").c_str()); };
    run(2.3);
    shot("1-start", 0);
    set("Record Length", 4 / 7.f); press("Record"); run(.1);            // two bars at 120: four seconds
    shot("2-armed", 1);
    for (int k = 0; k <= 160; ++k)
    {
        const double a = 6.2831853 * k / 160;
        set("Morph X", (float)(.52 + .30 * std::sin(a + .3) + .07 * std::sin(2 * a + 1.9)));
        set("Morph Y", (float)(.52 + .20 * std::cos(a) + .17 * std::sin(2 * a + .35)));
        run(.025);
        if (k == 100) shot("3-recording", 1);
    }
    run(1.5);
    VstMidiEvent m{}; m.type = kVstMidiType; m.byteSize = sizeof m; m.midiData[0] = (char)0x90; m.midiData[1] = 48; m.midiData[2] = 100;
    VstEvents ev{}; ev.numEvents = 1; ev.events[0] = (VstEvent*)&m; e->dispatcher(e, effProcessEvents, 0, 0, &ev, 0);
    run(1.2);
    shot("4-playing", 0);
    shot("5-spectrum", 5);

    e->dispatcher(e, effEditClose, 0, 0, nullptr, 0);
    DestroyWindow(top);
    e->dispatcher(e, effClose, 0, 0, nullptr, 0);
    std::printf("{\"editor\":1,\"w\":%d,\"h\":%d,\"tabs\":%d,\"blank\":[%s],\"automate\":%d,\"closed\":1}\n",
                w, h, 0, "", gAutomate);
    return 0;
}
