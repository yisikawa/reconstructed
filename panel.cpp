#include "palladium.h"

HWND  g_hwndPanel      = NULL;
HWND  g_hwndSchedule   = NULL;
HFONT g_hFontPanel     = NULL;
bool  g_panelUpdating  = false;
int   g_panelInitialCategory = -1;

static HWND  g_hwndCategory   = NULL;
static HWND  g_hwndEffectList = NULL;
static HMENU g_hMenuMain      = NULL;
static int   g_panelCategory  = 0;

// =============================================================================
// Effect panel (independent palette window)
// =============================================================================

void PositionEffectPanel(void)
{
    if (!g_hwndPanel || !g_hwndMain) return;
    RECT r, pr, wa;
    if (!GetWindowRect(g_hwndMain, &r)) return;
    if (!GetWindowRect(g_hwndPanel, &pr)) return;
    int w = pr.right - pr.left;
    int h = pr.bottom - pr.top;
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0)) {
        wa.left = 0;
        wa.top = 0;
        wa.right = GetSystemMetrics(SM_CXSCREEN);
        wa.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    int x = r.right + 8;
    if (x + w > wa.right) x = r.left - w - 8;
    if (x < wa.left) x = wa.left;
    int y = r.top;
    if (y + h > wa.bottom) y = wa.bottom - h;
    if (y < wa.top) y = wa.top;
    SetWindowPos(g_hwndPanel, NULL, x, y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void PopulatePanelList(int categoryIndex)
{
    if (!g_hwndEffectList) return;
    SendMessageA(g_hwndEffectList, LB_RESETCONTENT, 0, 0);
    if (categoryIndex < 0 || categoryIndex >= g_categoryCount) return;
    const EffectCategory* cat = &g_categories[categoryIndex];
    for (int i = 0; i < cat->count; i++) {
        const EffectNameEntry* e = &g_effectNames[cat->first + i];
        char buf[128];
        wsprintfA(buf, "%d %s", e->no, e->name);
        SendMessageA(g_hwndEffectList, LB_ADDSTRING, 0, (LPARAM)buf);
    }
}

void ApplyPanelEffect(int effectNo)
{
    // Always reload: a different row may share the same effect number
    // (e.g. 2967 サンダーIV / サンダーV) and its name must update the title.
    g_effectNo = effectNo;
    LoadEffect();
}

// Name of the entry currently selected in the panel list, if its number
// matches effectNo. Lets duplicate numbers (e.g. 2967) show the name of the
// chosen row in the main window title.
const char* PanelSelectedNameForEffect(int effectNo)
{
    if (!g_hwndPanel || !g_hwndEffectList) return NULL;
    if (g_panelCategory < 0 || g_panelCategory >= g_categoryCount) return NULL;
    const EffectCategory* cat = &g_categories[g_panelCategory];
    if (cat->count <= 0) return NULL;
    int sel = (int)SendMessageA(g_hwndEffectList, LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= cat->count) return NULL;
    const EffectNameEntry* e = &g_effectNames[cat->first + sel];
    if (e->no != effectNo) return NULL;
    return e->name;
}

void SyncPanelToCurrentEffect(void)
{
    if (!g_hwndPanel || !g_hwndEffectList || !g_hwndCategory) return;
    if (g_categoryCount == 0) return;
    // Keep the current selection if it already refers to an entry with this
    // effect number (duplicate numbers keep the row the user picked).
    if (g_panelCategory >= 0 && g_panelCategory < g_categoryCount) {
        const EffectCategory* curCat = &g_categories[g_panelCategory];
        int curSel = (int)SendMessageA(g_hwndEffectList, LB_GETCURSEL, 0, 0);
        if (curSel >= 0 && curSel < curCat->count &&
            g_effectNames[curCat->first + curSel].no == g_effectNo) {
            return;
        }
    }
    int foundIdx = -1;
    for (int i = 0; i < g_effectNameCount; i++) {
        if (g_effectNames[i].no == g_effectNo && g_effectNames[i].category >= 0) {
            foundIdx = i;
            break;
        }
    }
    if (foundIdx < 0) {
        g_panelUpdating = true;
        SendMessageA(g_hwndEffectList, LB_SETCURSEL, (WPARAM)-1, 0);
        g_panelUpdating = false;
        return;
    }
    int catIdx = g_effectNames[foundIdx].category;
    if (catIdx < 0 || catIdx >= g_categoryCount) return;
    if (catIdx != g_panelCategory) {
        g_panelCategory = catIdx;
        SendMessageA(g_hwndCategory, CB_SETCURSEL, (WPARAM)g_panelCategory, 0);
        PopulatePanelList(g_panelCategory);
    }
    int rel = foundIdx - g_categories[catIdx].first;
    g_panelUpdating = true;
    SendMessageA(g_hwndEffectList, LB_SETCURSEL, (WPARAM)rel, 0);
    SendMessageA(g_hwndEffectList, LB_SETTOPINDEX, (WPARAM)rel, 0);
    g_panelUpdating = false;
}

static void LayoutEffectPanel(HWND hWnd)
{
    if (!g_hwndCategory || !g_hwndEffectList) return;
    RECT rc;
    GetClientRect(hWnd, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    if (g_hwndSchedule) MoveWindow(g_hwndSchedule, 68, 8, cw - 76, 200, TRUE);
    MoveWindow(g_hwndCategory, 8, 34, cw - 16, 200, TRUE);
    MoveWindow(g_hwndEffectList, 8, 70, cw - 16, ch - 78, TRUE);
}

// Read an integer from [GENERIC] of .\ffxitool.ini. Non-numeric or empty
// values fall back to defaultValue (GetPrivateProfileIntA would return 0).
int ReadPanelIniInt(const char* key, int defaultValue)
{
    char buf[64];
    buf[0] = '\0';
    GetPrivateProfileStringA("GENERIC", key, "", buf, (DWORD)sizeof(buf), ".\\ffxitool.ini");
    const char* p = buf;
    while (*p == ' ' || *p == '\t') p++;
    bool neg = false;
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
        p++;
    }
    if (*p < '0' || *p > '9') return defaultValue;
    long val = 0;
    while (*p >= '0' && *p <= '9') {
        val = val * 10 + (*p - '0');
        if (val > 100000000L) return defaultValue;
        p++;
    }
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '\0') return defaultValue;
    return neg ? (int)-val : (int)val;
}

void SavePanelState(void)
{
    if (!g_hwndPanel) return;
    WritePrivateProfileStringA("GENERIC", "PANEL",
                               IsWindowVisible(g_hwndPanel) ? "1" : "0",
                               ".\\ffxitool.ini");
    char buf[32];
    wsprintfA(buf, "%d", g_panelCategory);
    WritePrivateProfileStringA("GENERIC", "PANEL_CATEGORY", buf, ".\\ffxitool.ini");
    wsprintfA(buf, "%d", g_effectNo);
    WritePrivateProfileStringA("GENERIC", "PANEL_EFFECT", buf, ".\\ffxitool.ini");
}

void ToggleEffectPanel(void)
{
    if (!g_hwndPanel) return;
    BOOL vis = IsWindowVisible(g_hwndPanel);
    ShowWindow(g_hwndPanel, vis ? SW_HIDE : SW_SHOWNOACTIVATE);
    if (!vis) PositionEffectPanel();
    if (g_hMenuMain) {
        CheckMenuItem(g_hMenuMain, IDM_TOGGLE_PANEL,
                      MF_BYCOMMAND | (vis ? MF_UNCHECKED : MF_CHECKED));
    }
    SavePanelState();
}

LRESULT CALLBACK PanelWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg) {
    case WM_SIZE:
        LayoutEffectPanel(hWnd);
        return 0;

    case WM_CLOSE:
        // Keep the palette window alive; just hide it and sync menu/ini.
        ShowWindow(hWnd, SW_HIDE);
        if (g_hMenuMain) {
            CheckMenuItem(g_hMenuMain, IDM_TOGGLE_PANEL, MF_BYCOMMAND | MF_UNCHECKED);
        }
        SavePanelState();
        return 0;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id == IDC_PANEL_SCHEDULE && code == CBN_SELCHANGE) {
            if (g_panelUpdating) return 0;
            int sel = (int)SendMessageA(g_hwndSchedule, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < g_scheduleCount) {
                lstrcpynA(g_selectedSchedule, g_schedules[sel], 5);
                LoadEffect();
            }
            return 0;
        }
        if (id == IDC_PANEL_LIST && code == LBN_SELCHANGE) {
            if (g_panelUpdating) return 0;
            if (g_panelCategory >= 0 && g_panelCategory < g_categoryCount) {
                const EffectCategory* cat = &g_categories[g_panelCategory];
                int sel = (int)SendMessageA(g_hwndEffectList, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < cat->count) {
                    int entryIdx = cat->first + sel;
                    ApplyPanelEffect(g_effectNames[entryIdx].no);
                }
            }
            SavePanelState();
            return 0;
        }
        if (id == IDC_PANEL_CATEGORY && code == CBN_SELCHANGE) {
            if (g_panelUpdating) return 0;
            int sel = (int)SendMessageA(g_hwndCategory, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < g_categoryCount) {
                g_panelCategory = sel;
                g_panelUpdating = true;
                PopulatePanelList(g_panelCategory);
                const EffectCategory* cat = &g_categories[g_panelCategory];
                for (int i = 0; i < cat->count; i++) {
                    if (g_effectNames[cat->first + i].no == g_effectNo) {
                        SendMessageA(g_hwndEffectList, LB_SETCURSEL, (WPARAM)i, 0);
                        break;
                    }
                }
                g_panelUpdating = false;
            }
            SavePanelState();
            return 0;
        }
        return 0;
    }

    case WM_DESTROY:
        g_hwndPanel = NULL;
        return 0;

    default:
        return DefWindowProcA(hWnd, uMsg, wParam, lParam);
    }
}

void CreateEffectPanel(HINSTANCE hInstance, bool visible)
{
    g_hFontPanel = CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                               0, "MS Gothic");

    RECT rc;
    rc.left = 0; rc.top = 0; rc.right = 220; rc.bottom = 400;
    AdjustWindowRectEx(&rc, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_TOOLWINDOW);

    // Create hidden so the palette never steals foreground/focus from the main
    // window; it is positioned first and then shown without activating.
    g_hwndPanel = CreateWindowExA(WS_EX_TOOLWINDOW, "PalladiumPanel", "エフェクト一覧",
                                  WS_POPUP | WS_CAPTION | WS_SYSMENU,
                                  CW_USEDEFAULT, CW_USEDEFAULT,
                                  rc.right - rc.left, rc.bottom - rc.top,
                                  g_hwndMain, NULL, hInstance, NULL);
    if (!g_hwndPanel) return;

    CreateWindowExA(0, "STATIC", "schedule",
                    WS_CHILD | WS_VISIBLE | SS_LEFT,
                    0, 0, 0, 0, g_hwndPanel, NULL, hInstance, NULL);
    g_hwndSchedule = CreateWindowExA(0, "COMBOBOX", "",
                                     WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                     0, 0, 0, 0, g_hwndPanel,
                                     (HMENU)(INT_PTR)IDC_PANEL_SCHEDULE, hInstance, NULL);
    g_hwndCategory = CreateWindowExA(0, "COMBOBOX", "",
                                     WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                     0, 0, 0, 0, g_hwndPanel,
                                     (HMENU)(INT_PTR)IDC_PANEL_CATEGORY, hInstance, NULL);
    g_hwndEffectList = CreateWindowExA(0, "LISTBOX", "",
                                       WS_CHILD | WS_VISIBLE | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL,
                                       0, 0, 0, 0, g_hwndPanel,
                                       (HMENU)(INT_PTR)IDC_PANEL_LIST, hInstance, NULL);

    SendMessageA(g_hwndPanel, WM_SETFONT, (WPARAM)g_hFontPanel, FALSE);
    if (g_hwndSchedule) SendMessageA(g_hwndSchedule, WM_SETFONT, (WPARAM)g_hFontPanel, FALSE);
    SendMessageA(g_hwndCategory, WM_SETFONT, (WPARAM)g_hFontPanel, FALSE);
    SendMessageA(g_hwndEffectList, WM_SETFONT, (WPARAM)g_hFontPanel, FALSE);
    RefreshScheduleCombo();

    g_panelCategory = 0;
    if (g_categoryCount > 0) {
        for (int i = 0; i < g_categoryCount; i++) {
            SendMessageA(g_hwndCategory, CB_ADDSTRING, 0, (LPARAM)g_categories[i].name);
        }
        if (g_panelInitialCategory >= 0 && g_panelInitialCategory < g_categoryCount) {
            g_panelCategory = g_panelInitialCategory;
        } else {
            for (int i = 0; i < g_effectNameCount; i++) {
                if (g_effectNames[i].no == g_effectNo && g_effectNames[i].category >= 0) {
                    g_panelCategory = g_effectNames[i].category;
                    break;
                }
            }
        }
        if (g_panelCategory < 0 || g_panelCategory >= g_categoryCount) g_panelCategory = 0;
        g_panelUpdating = true;
        SendMessageA(g_hwndCategory, CB_SETCURSEL, (WPARAM)g_panelCategory, 0);
        PopulatePanelList(g_panelCategory);
        const EffectCategory* cat = &g_categories[g_panelCategory];
        for (int i = 0; i < cat->count; i++) {
            if (g_effectNames[cat->first + i].no == g_effectNo) {
                SendMessageA(g_hwndEffectList, LB_SETCURSEL, (WPARAM)i, 0);
                SendMessageA(g_hwndEffectList, LB_SETTOPINDEX, (WPARAM)i, 0);
                break;
            }
        }
        g_panelUpdating = false;
    } else {
        PopulatePanelList(g_panelCategory);
    }
    LayoutEffectPanel(g_hwndPanel);
    PositionEffectPanel();
    if (visible) {
        ShowWindow(g_hwndPanel, SW_SHOWNOACTIVATE);
    }
    if (g_hMenuMain) {
        CheckMenuItem(g_hMenuMain, IDM_TOGGLE_PANEL,
                      MF_BYCOMMAND | (visible ? MF_CHECKED : MF_UNCHECKED));
    }
}

void CreateMainMenu(void)
{
    g_hMenuMain = CreateMenu();
    HMENU hView = CreatePopupMenu();
    AppendMenuA(hView, MF_STRING, IDM_TOGGLE_PANEL, "エフェクトパネル(&P)");
    AppendMenuA(hView, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hView, MF_STRING, IDM_EXIT, "終了(&X)");
    AppendMenuA(g_hMenuMain, MF_POPUP, (UINT_PTR)hView, "表示(&V)");
    SetMenu(g_hwndMain, g_hMenuMain);
}
