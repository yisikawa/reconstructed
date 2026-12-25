#include "palladium.h"

HWND  g_hwndPanel      = NULL;
HWND  g_hwndSchedule   = NULL;
HFONT g_hFontPanel     = NULL;
bool  g_panelUpdating  = false;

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
        // Display "ROM\10\9 ケアル" (DAT path without .DAT + name).
        char display[sizeof(e->path) + sizeof(e->name) + 2];
        lstrcpynA(display, e->path, (int)sizeof(display));
        int len = lstrlenA(display);
        if (len > 4 && _stricmp(display + len - 4, ".DAT") == 0) {
            display[len - 4] = '\0';
        }
        lstrcatA(display, " ");
        lstrcatA(display, e->name);
        SendMessageA(g_hwndEffectList, LB_ADDSTRING, 0, (LPARAM)display);
    }
}

void ApplyPanelEffect(int effectIndex)
{
    // Always reload: a different row may share the same DAT path and its name
    // must update the title. Reset the previous effect's schedule choice so the
    // new effect picks its own AltanaView default (main).
    g_effectIndex = effectIndex;
    if (g_selectedSchedule[0] != '\0') g_selectedSchedule[0] = '\0';
    LoadEffect();
}

// Name of the entry currently selected in the panel list, if its row index
// matches effectIndex. Lets rows sharing a DAT path show the name of the
// chosen row in the main window title.
const char* PanelSelectedNameForEffect(int effectIndex)
{
    if (!g_hwndPanel || !g_hwndEffectList) return NULL;
    if (g_panelCategory < 0 || g_panelCategory >= g_categoryCount) return NULL;
    const EffectCategory* cat = &g_categories[g_panelCategory];
    if (cat->count <= 0) return NULL;
    int sel = (int)SendMessageA(g_hwndEffectList, LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= cat->count) return NULL;
    if (cat->first + sel != effectIndex) return NULL;
    const EffectNameEntry* e = &g_effectNames[cat->first + sel];
    return e->name;
}

void SyncPanelToCurrentEffect(void)
{
    if (!g_hwndPanel || !g_hwndEffectList || !g_hwndCategory) return;
    if (g_effectIndex < 0 || g_effectIndex >= g_effectNameCount) {
        g_panelUpdating = true;
        SendMessageA(g_hwndEffectList, LB_SETCURSEL, (WPARAM)-1, 0);
        g_panelUpdating = false;
        return;
    }
    // Keep the current selection if it already refers to this row index.
    if (g_panelCategory >= 0 && g_panelCategory < g_categoryCount) {
        const EffectCategory* curCat = &g_categories[g_panelCategory];
        int curSel = (int)SendMessageA(g_hwndEffectList, LB_GETCURSEL, 0, 0);
        if (curSel >= 0 && curSel < curCat->count &&
            curCat->first + curSel == g_effectIndex) {
            return;
        }
    }
    const EffectNameEntry* entry = &g_effectNames[g_effectIndex];
    int catIdx = entry->category;
    if (catIdx < 0 || catIdx >= g_categoryCount) {
        g_panelUpdating = true;
        SendMessageA(g_hwndEffectList, LB_SETCURSEL, (WPARAM)-1, 0);
        g_panelUpdating = false;
        return;
    }
    if (catIdx != g_panelCategory) {
        g_panelCategory = catIdx;
        SendMessageA(g_hwndCategory, CB_SETCURSEL, (WPARAM)g_panelCategory, 0);
        PopulatePanelList(g_panelCategory);
    }
    int rel = g_effectIndex - g_categories[catIdx].first;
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
}

LRESULT CALLBACK PanelWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg) {
    case WM_SIZE:
        LayoutEffectPanel(hWnd);
        return 0;

    case WM_CLOSE:
        // Keep the palette window alive; just hide it and sync menu.
        ShowWindow(hWnd, SW_HIDE);
        if (g_hMenuMain) {
            CheckMenuItem(g_hMenuMain, IDM_TOGGLE_PANEL, MF_BYCOMMAND | MF_UNCHECKED);
        }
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
                    ApplyPanelEffect(cat->first + sel);
                }
            }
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
                if (g_effectIndex >= cat->first && g_effectIndex < cat->first + cat->count) {
                    SendMessageA(g_hwndEffectList, LB_SETCURSEL,
                                 (WPARAM)(g_effectIndex - cat->first), 0);
                }
                g_panelUpdating = false;
            }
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

void CreateEffectPanel(HINSTANCE hInstance)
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
        if (g_effectIndex >= 0 && g_effectIndex < g_effectNameCount &&
                   g_effectNames[g_effectIndex].category >= 0 &&
                   g_effectNames[g_effectIndex].category < g_categoryCount) {
            g_panelCategory = g_effectNames[g_effectIndex].category;
        }
        if (g_panelCategory < 0 || g_panelCategory >= g_categoryCount) g_panelCategory = 0;
        g_panelUpdating = true;
        SendMessageA(g_hwndCategory, CB_SETCURSEL, (WPARAM)g_panelCategory, 0);
        PopulatePanelList(g_panelCategory);
        const EffectCategory* cat = &g_categories[g_panelCategory];
        if (g_effectIndex >= cat->first && g_effectIndex < cat->first + cat->count) {
            int rel = g_effectIndex - cat->first;
            SendMessageA(g_hwndEffectList, LB_SETCURSEL, (WPARAM)rel, 0);
            SendMessageA(g_hwndEffectList, LB_SETTOPINDEX, (WPARAM)rel, 0);
        }
        g_panelUpdating = false;
    } else {
        PopulatePanelList(g_panelCategory);
    }
    LayoutEffectPanel(g_hwndPanel);
    PositionEffectPanel();
    ShowWindow(g_hwndPanel, SW_SHOWNOACTIVATE);
    if (g_hMenuMain) {
        CheckMenuItem(g_hMenuMain, IDM_TOGGLE_PANEL, MF_BYCOMMAND | MF_CHECKED);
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
