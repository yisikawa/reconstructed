// =============================================================================
// palladium_main.cpp -- reconstructed entry point of ffxitool5.exe
// Original binary : ffxitool5.exe ("FFXITool5", internal project name "Palladium")
// PE32 x86, built 2008-02-05, PDB: c:\MYDEV\ffxitools\Release\Palladium.pdb
// version string: Ver.8.02.05.0
// Reconstructed : from Ghidra 12.2 decompilation of ffxitool5.exe, using the
// shared modules in old_src/ (ffxi.cpp, ffxidx3d.cpp, Selenium.cpp)
// as references.
// Direct3D 9 port : the original used Direct3D 8 (d3d8.h / d3dx8math.h) and
// DirectSound 8. This source targets Direct3D 9 (d3d9.h /
// d3dx9.h) while keeping DirectSound 8 for audio.
// Build: see build.bat / Palladium.vcxproj (9 .cpp files + Palladium.rc)
// Notes:
// * The Japanese UI strings are stored in the source as UTF-8; compile with
// /source-charset:utf-8 /execution-charset:.932 to produce Shift-JIS bytes
// for the ANSI Win32 APIs (MessageBoxA / DrawTextA etc.).
// =============================================================================

#include "palladium.h"

HWND g_hwndMain = NULL;
int  g_effectIndex = 0;
EffectCategory g_categories[MAX_EFFECT_CATEGORIES];
int g_categoryCount = 0;
EffectNameEntry g_effectNames[4096];
int g_effectNameCount = 0;
char g_effectTitleName[68];

// =============================================================================
// Effect loading / window procedure / WinMain
// =============================================================================

// load effect at row g_effectIndex, update window title
int LoadEffect(void)
{
    if (g_pEffect) {
        FreeEffect(g_pEffect);
        delete g_pEffect;
        g_pEffect = NULL;
    }
    for (int i = 0; i < g_texCount; i++) {
        if (g_texCache[i].pTex) {
            g_texCache[i].pTex->Release();
            g_texCache[i].pTex = NULL;
        }
    }
    g_texCount = 0;
    g_debugLog[0] = '\0';

    if (g_effectIndex < 0 || g_effectIndex >= g_effectNameCount) {
        char title[512];
        wsprintfA(title, "FFXITool5 %s %s", "", FFXITOOL_VERSION);
        SetWindowTextA(g_hwndMain, title);
        SyncPanelToCurrentEffect();
        return 0;
    }

    const EffectNameEntry* entry = &g_effectNames[g_effectIndex];
    const char* name = PanelSelectedNameForEffect(g_effectIndex);
    if (!name || name[0] == '\0') name = entry->name;

    bool loaded = g_effectFile.LoadDirect(entry->path);
    if (loaded && g_effectFile.pdat && g_effectFile.dwSize) {
        EnumerateSchedules(&g_effectFile);
        ChooseDefaultSchedule();
        RefreshScheduleCombo();
        BYTE* pdat = g_effectFile.pdat;
        DWORD rootFlags = *(DWORD*)(pdat + 4);
        DWORD rootNext = (rootFlags >> 7) & 0x7ffff;
        if (rootNext != 0 && rootNext * 16 <= g_effectFile.dwSize && (rootFlags & 0x7f) == 1) {
            // register all type 0x20 image chunks
            BYTE* p = pdat;
            while (true) {
                DWORD flags = *(DWORD*)(p + 4);
                if ((flags & 0x7f) == 0x20) {
                    RegisterTextureChunk(p + 0x10);
                }
                DWORD nxt = (flags >> 7) & 0x7ffff;
                if (nxt == 0) break;
                BYTE* p2 = p + nxt * 16;
                if (p2 >= pdat + g_effectFile.dwSize) break;
                p = p2;
            }

            g_pEffect = new Effect();
            ZeroMemory(g_pEffect, sizeof(Effect));
            // Load the schedule selected in the palette (main / mai0 / sub0 / tgt0 ...).
            DWORD scheduleId = MAKEFOURCC('m', 'a', 'i', 'n');
            if (g_selectedSchedule[0] != '\0')
                memcpy(&scheduleId, g_selectedSchedule, 4);
            if (FindMainChunk(g_pEffect, &g_effectFile, scheduleId)) {
                lstrcpynA(g_effectTitleName, name, sizeof(g_effectTitleName));
                char title[512];
                int dirLen = lstrlenA(g_ffxiDir);
                wsprintfA(title, "FFXITool5 %s %s %s",
                          g_effectTitleName,
                          g_effectFile.filename + dirLen, FFXITOOL_VERSION);
                SetWindowTextA(g_hwndMain, title);
                SyncPanelToCurrentEffect();
                return 1;
            }
            FreeEffect(g_pEffect);
            delete g_pEffect;
            g_pEffect = NULL;

            char title[512];
            int dirLen = lstrlenA(g_ffxiDir);
            wsprintfA(title, "FFXITool5 %s %s",
                      g_effectFile.filename + dirLen, FFXITOOL_VERSION);
            SetWindowTextA(g_hwndMain, title);
            SyncPanelToCurrentEffect();
            return 0;
        }
    }

    char title[512];
    wsprintfA(title, "FFXITool5 %s %s", name, FFXITOOL_VERSION);
    SetWindowTextA(g_hwndMain, title);
    SyncPanelToCurrentEffect();
    return 0;
}

// window procedure (created manually during Ghidra analysis)
LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg) {
    case WM_KEYDOWN:
        if (wParam == 'k') {
            for (int i = 0; i < 1001; i++) {
                if (g_effectIndex + 1 >= g_effectNameCount) break;
                g_effectIndex++;
                if (LoadEffect()) return 0;
            }
            return 0;
        }
        if (wParam == 'm') {
            for (int i = 0; i < 1001; i++) {
                if (g_effectIndex - 1 < 0) break;
                g_effectIndex--;
                if (LoadEffect()) return 0;
            }
            return 0;
        }
        if (wParam == VK_SPACE) {
            LoadEffect();
            return 0;
        }
        return 0;

    case WM_MOVE:
        if (g_hwndPanel && IsWindowVisible(g_hwndPanel)) PositionEffectPanel();
        return 0;

    case WM_DESTROY:
        if (g_hwndPanel) {
            DestroyWindow(g_hwndPanel);
            g_hwndPanel = NULL;
        }
        PostQuitMessage(0);
        return 0;

    case WM_SIZE:
        return DefWindowProcA(hWnd, uMsg, wParam, lParam);

    case WM_CREATE:
        return 0;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDM_TOGGLE_PANEL) {
            ToggleEffectPanel();
            return 0;
        }
        if (id == IDM_EXIT) {
            PostMessageA(hWnd, WM_CLOSE, 0, 0);
            return 0;
        }
        return 0;
    }

    default:
        return DefWindowProcA(hWnd, uMsg, wParam, lParam);
    }
}

// WinMain
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    (void)hPrevInstance;
    (void)lpCmdLine;

    InitFFXIDataFolder();

    HFONT hFont = CreateFontA(0x0c, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0x30, "Arial");

    WNDCLASSA wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.hIcon         = LoadIconA(hInstance, "main");
    wc.hCursor       = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(4 /*BLACK_BRUSH*/);
    wc.lpszClassName = "Palladium";

    if (!RegisterClassA(&wc)) {
        MessageBoxA(NULL, "RegisterClass failed", "error", MB_OK | MB_ICONEXCLAMATION);
        ExitProcess(1);
    }

    WNDCLASSA wcPanel;
    ZeroMemory(&wcPanel, sizeof(wcPanel));
    wcPanel.lpfnWndProc   = PanelWndProc;
    wcPanel.hInstance     = hInstance;
    wcPanel.hCursor       = LoadCursorA(NULL, IDC_ARROW);
    wcPanel.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wcPanel.lpszClassName = "PalladiumPanel";
    RegisterClassA(&wcPanel);

    g_hwndMain = CreateWindowExA(0, "Palladium", "FFXIエフェクトビュア",
                                 WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                 0x280, 0x1e0, NULL, NULL, hInstance, NULL);
    MSG msg;
    ZeroMemory(&msg, sizeof(msg));
    if (!g_hwndMain) {
        return (int)msg.wParam;
    }

    CreateMainMenu();

    if (InitD3D(g_hwndMain)) {
        g_bD3DReady = 1;
        // Direct3D 9 / D3DX9 font creation (original D3DX8 used D3DXCreateFont(hDevice, HFONT, &pFont))
        D3DXFONT_DESCA fd;
        ZeroMemory(&fd, sizeof(fd));
        fd.Height         = 12;
        fd.Width          = 0;
        fd.Weight         = FW_NORMAL;
        fd.MipLevels      = 1;
        fd.Italic         = FALSE;
        fd.CharSet        = DEFAULT_CHARSET;
        fd.OutputPrecision = OUT_DEFAULT_PRECIS;
        fd.Quality        = DEFAULT_QUALITY;
        fd.PitchAndFamily = 0x30;
        lstrcpyA(fd.FaceName, "Arial");
        D3DXCreateFontIndirectA(g_pD3DDevice, &fd, &g_pFont);
    } else {
        MessageBoxA(NULL, "Direct3D9の初期化に失敗・・(- -)", "error", MB_OK | MB_ICONEXCLAMATION);
    }

    if (!InitSoundDS(g_hwndMain)) {
        MessageBoxA(NULL, "DirectSound8の初期化に失敗・・(- -)", "error", MB_OK | MB_ICONEXCLAMATION);
    }

    ShowWindow(g_hwndMain, nCmdShow);
    UpdateWindow(g_hwndMain);
    SetFocus(g_hwndMain);

    // ---- parse effect list (*EFFECT INFO section) ----
    // effect_renew.txt ("path,name") is the only list; DATs are opened by
    // relative path. File is UTF-8; names are converted to ANSI (CP932).
    FILE* fp = fopen(".\\effect_renew.txt", "r");
    if (fp) {
        char line[256];
        bool inEffectInfo = false;
        int currentCategory = -1;
        while (fgets(line, 0xff, fp)) {
            char* p = line;
            if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF)
                p += 3; // UTF-8 BOM
            if (p[0] == '/') {
                // Inside *EFFECT INFO, "//name" without a comma is a category
                // heading. Other comment lines (e.g. "//2910,br_s") are ignored.
                if (inEffectInfo && p[1] == '/') {
                    char rest[256];
                    lstrcpynA(rest, p + 2, (int)sizeof(rest));
                    for (char* q = rest; *q; q++) {
                        if (*q == '\r' || *q == '\n') { *q = '\0'; break; }
                    }
                    if (rest[0] != '\0' && strchr(rest, ',') == NULL &&
                        g_categoryCount < MAX_EFFECT_CATEGORIES) {
                        EffectCategory* cat = &g_categories[g_categoryCount];
                        cat->first = g_effectNameCount;
                        cat->count = 0;
                        char converted[256];
                        const char* stored = rest;
                        if (Utf8ToAnsi(rest, converted, (int)sizeof(converted)))
                            stored = converted;
                        lstrcpynA(cat->name, stored, 64);
                        currentCategory = g_categoryCount;
                        g_categoryCount++;
                    }
                }
                continue;
            }
            if (p[0] == '*') {
                inEffectInfo = (strncmp(p + 1, "EFFECT INFO", 11) == 0);
            } else if (inEffectInfo) {
                char* comma = strchr(p, ',');
                if (!comma) continue;
                char path[256];
                path[0] = '\0';
                char* name = comma + 1;
                // "path,name": path is up to the comma, name follows it
                int pathLen = (int)(comma - p);
                if (pathLen >= (int)sizeof(path)) pathLen = (int)sizeof(path) - 1;
                memcpy(path, p, pathLen);
                path[pathLen] = '\0';
                for (char* q = name; *q; q++) {
                    if (*q == '\r' || *q == '\n') *q = '\0';
                }
                if (g_effectNameCount < (int)(sizeof(g_effectNames) / sizeof(g_effectNames[0]))) {
                    lstrcpynA(g_effectNames[g_effectNameCount].path, path,
                              (int)sizeof(g_effectNames[g_effectNameCount].path));
                    char converted[256];
                    const char* stored = name;
                    if (Utf8ToAnsi(name, converted, (int)sizeof(converted)))
                        stored = converted;
                    lstrcpynA(g_effectNames[g_effectNameCount].name, stored, 64);
                    g_effectNames[g_effectNameCount].category = currentCategory;
                    if (currentCategory >= 0)
                        g_categories[currentCategory].count++;
                    g_effectNameCount++;
                }
            }
        }
        fclose(fp);
    }

    // ---- restore panel state from .\ffxitool.ini ----
    int iniVisible = ReadPanelIniInt("PANEL", 1);
    int iniCat = ReadPanelIniInt("PANEL_CATEGORY", -1);
    int iniIndex = ReadPanelIniInt("PANEL_INDEX", -1);
    if (iniIndex >= 0 && iniIndex < g_effectNameCount && g_effectNames[iniIndex].category >= 0)
        g_effectIndex = iniIndex;
    g_panelInitialCategory = (iniCat >= 0 && iniCat < g_categoryCount) ? iniCat : -1;

    // Load the effect before creating the panel: SyncPanelToCurrentEffect is a
    // no-op while the panel does not exist, so the saved PANEL_CATEGORY restored
    // by CreateEffectPanel is not overridden when the effect lives in another
    // category.
    LoadEffect();
    CreateEffectPanel(hInstance, iniVisible != 0);

    DWORD dwTime = timeGetTime();
    while (true) {
        while (!PeekMessageA(&msg, NULL, 0, 0, 0)) {
            DWORD now = timeGetTime();
            if (now < dwTime) {
                Sleep(2);
            } else {
                if (g_pEffect) {
                    UpdateEffectFrame(g_pEffect);
                    UpdateEffectFrame(g_pEffect);
                }
                RenderFrame();
                dwTime += 0x21; // 33 ms (~30 fps)
                Sleep(1);
            }
        }
        if (!GetMessageA(&msg, NULL, 0, 0)) break;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    // ---- cleanup ----
    if (g_pEffect) {
        FreeEffect(g_pEffect);
        delete g_pEffect;
        g_pEffect = NULL;
    }
    for (int i = 0; i < g_texCount; i++) {
        if (g_texCache[i].pTex) {
            g_texCache[i].pTex->Release();
            g_texCache[i].pTex = NULL;
        }
    }
    g_texCount = 0;
    if (g_pFont) {
        g_pFont->Release();
        g_pFont = NULL;
    }
    DeleteObject(hFont);
    if (g_hFontPanel) {
        DeleteObject(g_hFontPanel);
        g_hFontPanel = NULL;
    }
    CleanUpD3D();
    CleanUpDS();
    return (int)msg.wParam;
}


