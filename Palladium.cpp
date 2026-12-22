// =============================================================================
// Palladium.cpp  --  reconstructed source of ffxitool5.exe
//
// Original binary : ffxitool5.exe ("FFXITool5", internal project name "Palladium")
//                   PE32 x86, built 2008-02-05, PDB: c:\MYDEV\ffxitools\Release\Palladium.pdb
//                   version string: Ver.8.02.05.0
// Reconstructed   : from Ghidra 12.2 decompilation of ffxitool5.exe, using the
//                   shared modules in old_src/ (ffxi.cpp, ffxidx3d.cpp, Selenium.cpp)
//                   as references.
//
// Direct3D 9 port : the original used Direct3D 8 (d3d8.h / d3dx8math.h) and
//                   DirectSound 8.  This source targets Direct3D 9 (d3d9.h /
//                   d3dx9.h) while keeping DirectSound 8 for audio.
//
// Build (Visual Studio, DirectX SDK June 2010 or later for d3dx9.h/d3dx9.lib):
//   cl /LD ... (not a DLL)   cl /EHsc /MT /source-charset:utf-8 /execution-charset:.932 Palladium.cpp
//   + Palladium.rc (icon "main")
//
// Notes:
//   * Functions are ordered/annotated with the original ffxitool5.exe addresses.
//   * The Japanese UI strings are stored in this file as UTF-8; compile with
//     /source-charset:utf-8 /execution-charset:.932 to produce Shift-JIS bytes
//     for the ANSI Win32 APIs (MessageBoxA / DrawTextA etc.).
// =============================================================================

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>
#include <d3d9.h>
#include <d3dx9.h>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dsound.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "d3dx9.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")

// -----------------------------------------------------------------------------
// Constants / globals (original addresses in comments)
// -----------------------------------------------------------------------------
#define FFXITOOL_VERSION "Ver.8.02.05.0"

char g_ffxiDir[512];                                   // 0x43f0a0
LPDIRECT3D9         g_pD3D       = NULL;               // 0x43f3bc
LPDIRECT3DDEVICE9   g_pD3DDevice = NULL;               // 0x43f3c0
BOOL                g_bSetupOK   = FALSE;              // 0x43f3c4
HWND                g_hwndMain   = NULL;               // 0x43f3c8
BOOL                g_bD3DReady  = FALSE;              // 0x49e418
ID3DXFont*          g_pFont      = NULL;               // 0x49e41c
D3DCAPS9            g_d3dCaps;

LPDIRECTSOUND8      g_pDSD       = NULL;               // 0x43f2a0
LPDIRECTSOUNDBUFFER g_pDSP       = NULL;               // 0x43f2a4
BOOL                g_bDSOK      = FALSE;              // 0x43f2a8

int                 g_effectNo   = 0xB20;              // 0x43a2f0 (initial value 2848)
char                g_debugLog[4096];                  // 0x4403d8 (accumulated parser log)

static const float RAND_SCALE = 3.0518509e-05f;        // 0x4301c0: rand()/32767.5

// -----------------------------------------------------------------------------
// FFXI DAT container structures (old_src/ffxi.h)
// -----------------------------------------------------------------------------
#pragma pack(push, 1)
struct DATHEAD
{
    DWORD id;
    unsigned long type : 7;
    long next : 19;
    long is_shadow : 1;
    long is_extracted : 1;
    long ver_num : 3;
    long is_virtual : 1;
};

struct D3DTEXVERTEX
{
    float x, y, z;      // position
    float hx, hy, hz;   // normal
    DWORD color;        // ARGB
    float tu, tv;       // UV
};
#pragma pack(pop)

#define D3DFVF_TEXVERTEX (D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_NORMAL | D3DFVF_TEX1)
#define FVF_SIMPLE       (D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1)

// Simple 24-byte vertex used by effect element rendering (0x142 / stride 0x18)
struct SimpleVertex
{
    float x, y, z;
    DWORD color;
    float u, v;
};

// -----------------------------------------------------------------------------
// Texture cache (original: 0x4413d8 entries, stride 0x15, count 0x49e420)
// -----------------------------------------------------------------------------
struct TexCacheEntry
{
    char id[16];
    BYTE used;
    IDirect3DTexture9* pTex;
};

#define MAX_TEXTURES 4096
static TexCacheEntry g_texCache[MAX_TEXTURES];
static int g_texCount = 0;                              // 0x49e420

// -----------------------------------------------------------------------------
// FFXIFile (original object at 0x49e428, size 0x11c)
// -----------------------------------------------------------------------------
struct FFXIFile
{
    BYTE* pData;                // +0x00 iteration cursor (old_src FFXIFile::pData)
    char  filename[256];        // +0x04
    SYSTEMTIME filetime;        // +0x104
    BYTE* pdat;                 // +0x114
    DWORD dwSize;               // +0x118

    FFXIFile()
        : pData(NULL), pdat(NULL), dwSize(0)
    {
        filename[0] = '\0';
        ZeroMemory(&filetime, sizeof(filetime));
    }
    ~FFXIFile()
    {
        if (pdat) { delete[] pdat; pdat = NULL; }
        dwSize = 0;
        pData = NULL;
    }

    bool LoadFile();                    // 0x401360
    bool Load(DWORD fno);               // 0x401440
    DATHEAD* FindChunk(DWORD id, int type); // 0x402d00
};

static FFXIFile g_effectFile;           // 0x49e428
static FFXIFile g_sharedFile;           // ROM\0\0.DAT (shared common effect chunks)
static bool     g_sharedReady = false;

// -----------------------------------------------------------------------------
// Effect / particle data structures (see REPORT.md)
// -----------------------------------------------------------------------------
struct Effect;
struct EffectGroup;
struct SoundElement;
class  EffectElement;
class  WaveBuffer;

struct Particle
{
    int   age;          // [0]      age counter
    float pos[3];       // [1..3]   position
    float rot[3];       // [4..6]   rotation (X,Y,Z)
    float scale[3];     // [7..9]   scale (default 1.0)
    float uv[2];        // [10..11] UV offset (u,v)
    float dpos[3];      // [12..14] per-frame position delta
    float drot[3];      // [15..17] per-frame rotation delta
    float dscale[3];    // [18..20] per-frame scale delta
    float duv[2];       // [21..22] per-frame UV delta
};

struct SoundElement
{
    BYTE*       chunk;      // +0x00 sound chunk (type 0x3d)
    int         curTime;    // +0x04
    int         maxTime;    // +0x08 (timeline short +6)
    int         field0c;    // +0x0c
    FFXIFile*   file;       // +0x10
    DWORD       soundNo;    // +0x14 (chunk+0x18)
    WaveBuffer* wave;       // +0x18
    int         started;    // +0x1c
};

#define MAX_GROUP_PARTICLES 1024
#define MAX_EFFECT_CHILDREN 256

struct EffectGroup           // original size 0x2430
{
    BYTE*       chunk;          // +0x0000 type-5 chunk
    BYTE*       list1;          // +0x0004 subchunk list A
    BYTE*       list2;          // +0x0008 subchunk list B
    BYTE*       list3;          // +0x000c subchunk list C
    BYTE*       list4;          // +0x0010 subchunk list D
    int         curFrame;       // +0x0014
    int         duration;       // +0x0018 (timeline short +6)
    int         particleLife;   // +0x001c (type-1 record ushort +0x22)
    FFXIFile*   file;           // +0x0020
    Particle*   particles[MAX_GROUP_PARTICLES]; // +0x0024
    int         particleCount;  // +0x1024
    int         spawnCounter;   // +0x1028
    EffectElement* element;     // +0x102c
    BYTE*       table1[256];    // +0x1030
    BYTE*       table2[256];    // +0x1430
    BYTE*       table3[256];    // +0x1830
    BYTE*       table4[256];    // +0x1c30
    BYTE*       table5[256];    // +0x2030 (keyframe payload pointers)
};

struct Effect               // original size 0xc2c
{
    BYTE*        mainChunk;     // +0x000
    BYTE*        table04;       // +0x004 (main + [main+0x20])
    BYTE*        timeline;      // +0x008 (main + [main+0x24])
    BYTE*        table0c;       // +0x00c (main + [main+0x28])
    int          eventTime;     // +0x010
    int          mainValue;     // +0x014 (main + [main+0x2c])
    FFXIFile*    file;          // +0x018
    EffectGroup* groups[MAX_EFFECT_CHILDREN]; // +0x01c
    int          groupCount;    // +0x41c
    Effect*      subEffects[MAX_EFFECT_CHILDREN]; // +0x420
    int          subCount;      // +0x820
    SoundElement* sounds[MAX_EFFECT_CHILDREN]; // +0x824
    int          soundCount;    // +0xc24
    int          frame;         // +0xc28
};

static Effect* g_pEffect = NULL;   // 0x49e424

// Effect names loaded from effect.txt (original table at 0x45641c, 0x48 stride)
struct EffectNameEntry
{
    int  no;
    char name[64];
    int  category;   // index into g_categories; -1 if outside any category
};
#define MAX_EFFECT_CATEGORIES 16
struct EffectCategory
{
    char name[64];
    int  first;      // first index in g_effectNames
    int  count;      // number of entries in this category
};
static EffectCategory g_categories[MAX_EFFECT_CATEGORIES];
static int  g_categoryCount = 0;
static EffectNameEntry g_effectNames[4096];
static int  g_effectNameCount = 0;
static char g_effectTitleName[68];  // 0x4563d8

// Effect panel (owner-drawn palette with standard Win32 controls)
#define IDM_TOGGLE_PANEL 1001
#define IDM_EXIT 1002
#define IDC_PANEL_CATEGORY 2001
#define IDC_PANEL_LIST 2002
#define IDC_PANEL_SCHEDULE 2003
#define MAX_SCHEDULES 64
static HWND  g_hwndPanel      = NULL;
static HWND  g_hwndCategory   = NULL;
static HWND  g_hwndEffectList = NULL;
static HWND  g_hwndSchedule   = NULL;
static HMENU g_hMenuMain      = NULL;
static HFONT g_hFontPanel     = NULL;
static bool  g_panelUpdating  = false;
static int   g_panelCategory  = 0;
static int   g_panelInitialCategory = -1;   // PANEL_CATEGORY read from ini (-1 = auto)
static char  g_schedules[MAX_SCHEDULES][5];
static int   g_scheduleCount  = 0;
static char  g_selectedSchedule[5] = "";

// Convert UTF-8 to ANSI (CP932/CP_ACP). On failure dst is left untouched.
static bool Utf8ToAnsi(const char* src, char* dst, int cbDst)
{
    wchar_t wname[256];
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, wname,
                            (int)(sizeof(wname) / sizeof(wname[0]))) <= 0)
        return false;
    return WideCharToMultiByte(CP_ACP, 0, wname, -1, dst, cbDst, NULL, NULL) > 0;
}

// -----------------------------------------------------------------------------
// Small utilities
// -----------------------------------------------------------------------------
static inline float Rand01()
{
    return (float)rand() * RAND_SCALE;
}

void DebugPrintf(LPCSTR fmt, ...)                  // 0x402d70
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    wvsprintfA(buf, fmt, ap);
    va_end(ap);
    int len = lstrlenA(buf);
    if (len > 0 && buf[len - 1] != '\n') lstrcatA(buf, "\r\n");
    OutputDebugStringA(buf);
}

void LogAppend(const char* fmt, ...)
{
    int len = lstrlenA(g_debugLog);
    if (len >= (int)sizeof(g_debugLog) - 2) return;
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(g_debugLog + len, sizeof(g_debugLog) - len - 1, fmt, ap);
    va_end(ap);
    g_debugLog[sizeof(g_debugLog) - 1] = '\0';
}

// -----------------------------------------------------------------------------
// FFXI install folder / VTABLE.FTAB LE lookups (old_src/ffxi.cpp, ffxitool5
// version supports ROM1..ROM5)
// -----------------------------------------------------------------------------
void InitFFXIDataFolder(void)                       // 0x401000
{
    HKEY hKey;
    g_ffxiDir[0] = '\0';
    if (ERROR_SUCCESS == RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\PlayOnline\\InstallFolder", 0, KEY_READ, &hKey)) {
        DWORD dwData = sizeof(g_ffxiDir);
        DWORD dwType = REG_SZ;
        RegQueryValueExA(hKey, "0001", NULL, &dwType, (LPBYTE)g_ffxiDir, &dwData);
        RegCloseKey(hKey);
    }
    if (!g_ffxiDir[0]) {
        MessageBoxA(NULL,
            "FinalFantasyXIのインストールしてる形跡ないよ？\n場所わかんないからFFXIフォルダにこれ置いて実行してね。",
            "隊長！！FFXI発見成りませんでした！！", MB_OK);
        GetCurrentDirectoryA(sizeof(g_ffxiDir), g_ffxiDir);
    }
    int len = lstrlenA(g_ffxiDir);
    if (len > 0 && g_ffxiDir[len - 1] != '\\') {
        lstrcatA(g_ffxiDir, "\\");
    }
}

// 0x4010d0 -- fastcall in the original (dwV in EDI), normal signature here.
// ffxitool5 supports ROM1..ROM5 (old_src/ffxi.cpp only had ROM1..3).
static DWORD _GetFileNameFromIDsub(DWORD dwV, DWORD dwID)
{
    if (dwV == 0 || dwV > 5) return 0;

    HANDLE hFile;
    char fname[512];
    DWORD dwRead;
    BYTE v;
    WORD f;

    lstrcpyA(fname, g_ffxiDir);
    if (dwV == 1) lstrcatA(fname, "VTABLE.DAT");
    else          wsprintfA(fname, "%sROM%d\\VTABLE%d.DAT", g_ffxiDir, dwV, dwV);

    hFile = CreateFileA(fname, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;
    DWORD dwSize = GetFileSize(hFile, NULL);
    SetFilePointer(hFile, dwID, NULL, FILE_BEGIN);
    ReadFile(hFile, &v, 1, &dwRead, NULL);
    CloseHandle(hFile);
    if (dwRead != 1) return 0;
    if (dwID >= dwSize) return 0;
    if (v == 0) return 0;

    lstrcpyA(fname, g_ffxiDir);
    if (dwV == 1) lstrcatA(fname, "FTABLE.DAT");
    else          wsprintfA(fname, "%sROM%d\\FTABLE%d.DAT", g_ffxiDir, dwV, dwV);

    hFile = CreateFileA(fname, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;
    SetFilePointer(hFile, dwID * 2, NULL, FILE_BEGIN);
    ReadFile(hFile, &f, 2, &dwRead, NULL);
    CloseHandle(hFile);
    if (dwRead != 2) return 0;
    return (DWORD)MAKELONG(f, v);
}

DWORD GetFIDFromID(DWORD dwID)                      // 0x401280
{
    // Binary tries version 5,4,3,2,1 (old_src did 3,2,1)
    for (DWORD v = 5; v >= 1; --v) {
        DWORD id = _GetFileNameFromIDsub(v, dwID);
        if (id != 0) return id;
    }
    return 0;
}

BOOL GetFileNameFromID(LPSTR filename, DWORD dwID)  // 0x4012e0
{
    DWORD id = GetFIDFromID(dwID);
    if (id == 0) return FALSE;
    DWORD no = LOWORD(id);
    WORD  ver = HIWORD(id);
    if (ver == 1) wsprintfA(filename, "%sROM\\%d\\%d.DAT",   g_ffxiDir, no / 0x80, no % 0x80);
    else          wsprintfA(filename, "%sROM%d\\%d\\%d.DAT", g_ffxiDir, ver, no / 0x80, no % 0x80);
    return TRUE;
}

bool FFXIFile::LoadFile()                           // 0x401360
{
    pData = NULL;
    if (pdat) { delete[] pdat; pdat = NULL; }
    dwSize = 0;
    pData = NULL;

    HANDLE hFile = CreateFileA(filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    DWORD size = GetFileSize(hFile, NULL);
    dwSize = size;
    pdat = new BYTE[size];
    DWORD read = 0;
    ReadFile(hFile, pdat, dwSize, &read, NULL);

    FILETIME ftLocal, ftLocal2;
    GetFileTime(hFile, NULL, NULL, &ftLocal);
    FileTimeToLocalFileTime(&ftLocal, &ftLocal2);
    FileTimeToSystemTime(&ftLocal2, &filetime);
    CloseHandle(hFile);
    return true;
}

bool FFXIFile::Load(DWORD fno)                      // 0x401440
{
    dwSize = 0;
    if (pdat) { delete[] pdat; pdat = NULL; }
    pData = NULL;
    if (!GetFileNameFromID(filename, fno)) return false;
    return LoadFile();
}

// 0x402d00: walk FFXI DAT chunk chain (DATHEAD: id, type:7, next:19, ...)
DATHEAD* FFXIFile::FindChunk(DWORD id, int type)
{
    if (!pdat) return NULL;
    BYTE* p = pdat;
    while (p) {
        DATHEAD* h = (DATHEAD*)p;
        if (h->id == id) {
            if (type < 0 || (int)(h->type & 0x7f) == type) return h;
        }
        DWORD flags = *(DWORD*)(p + 4);
        DWORD next = (flags >> 7) & 0x7ffff;
        if (next == 0) return NULL;
        p += next * 16;
        if (p >= pdat + dwSize) return NULL;
    }
    return NULL;
}

// Search primary DAT first, then the shared ROM\0\0.DAT for missing chunks
// (e.g. 2801 ケアル's mdam sub-effect).
static DATHEAD* FindChunkFallback(FFXIFile* primary, DWORD id, int type, FFXIFile** usedFile)
{
    if (usedFile) *usedFile = primary;
    if (primary) {
        DATHEAD* h = primary->FindChunk(id, type);
        if (h) return h;
    }
    if (g_sharedReady && primary != &g_sharedFile) {
        DATHEAD* h = g_sharedFile.FindChunk(id, type);
        if (h) {
            if (usedFile) *usedFile = &g_sharedFile;
            return h;
        }
    }
    return NULL;
}

// -----------------------------------------------------------------------------
// Direct3D 9 helpers (ported from old_src/ffxidx3d.cpp, original addresses
// 0x401580 CreatTex / 0x401740 InitD3D / 0x4018d0 CleanUpD3D)
// -----------------------------------------------------------------------------
IDirect3DTexture9* CreatTex(LPSTR dat)              // 0x401580
{
    IDirect3DTexture9* pTex = NULL;
    UINT xx = *(UINT*)(dat + 4);
    UINT yy = *(UINT*)(dat + 8);
    D3DLOCKED_RECT rc;
    HRESULT hr;

    if (*(DWORD*)(dat + 0x28) == 'DXT3') {
        hr = g_pD3DDevice->CreateTexture(xx, yy, 1, 0, D3DFMT_DXT3, D3DPOOL_MANAGED, &pTex, NULL);
        if (hr != D3D_OK) return NULL;
        hr = pTex->LockRect(0, &rc, NULL, 0);
        if (hr == D3D_OK) {
            CopyMemory(rc.pBits, dat + 0x28 + 12, (xx / 4) * (yy / 4) * 16);
            pTex->UnlockRect(0);
        }
        return pTex;
    }

    if (*(DWORD*)(dat + 0x28) == 'DXT1') {
        hr = g_pD3DDevice->CreateTexture(xx, yy, 1, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &pTex, NULL);
        if (hr != D3D_OK) return NULL;
        hr = pTex->LockRect(0, &rc, NULL, 0);
        if (hr == D3D_OK) {
            CopyMemory(rc.pBits, dat + 0x28 + 12, (xx / 4) * (yy / 4) * 8);
            pTex->UnlockRect(0);
        }
        return pTex;
    }

    hr = g_pD3DDevice->CreateTexture(xx, yy, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &pTex, NULL);
    if (hr != D3D_OK) return NULL;
    hr = pTex->LockRect(0, &rc, NULL, 0);
    if (hr == D3D_OK) {
        for (DWORD jy = 0; jy < yy; jy++) {
            for (DWORD jx = 0; jx < xx; jx++) {
                DWORD* pp  = (DWORD*)rc.pBits;
                BYTE*  idx = (BYTE*)(dat + 0x28 + 0x400);
                DWORD* pal = (DWORD*)(dat + 0x28);
                pp[(yy - jy - 1) * xx + jx] = pal[idx[jy * xx + jx]];
            }
        }
        pTex->UnlockRect(0);
    }
    return pTex;
}

BOOL InitD3D(HWND hwnd)                             // 0x401740
{
    if (g_bSetupOK) return TRUE;
    if (g_pD3D) return FALSE;

    g_pD3D = Direct3DCreate9(D3D_SDK_VERSION);
    if (!g_pD3D) return FALSE;

    D3DDISPLAYMODE disp_mode;
    HRESULT hr = g_pD3D->GetAdapterDisplayMode(D3DADAPTER_DEFAULT, &disp_mode);
    if (FAILED(hr)) {
        g_pD3D->Release();
        g_pD3D = NULL;
        return FALSE;
    }

    D3DPRESENT_PARAMETERS pp;
    ZeroMemory(&pp, sizeof(pp));
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = disp_mode.Format;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D16;
    pp.BackBufferCount = 1;
    pp.hDeviceWindow = hwnd;

    // Original reads/writes GENERIC/LEVEL in .\ffxitool.ini (value not used for device type)
    UINT flgSoft = GetPrivateProfileIntA("GENERIC", "LEVEL", 1, ".\\ffxitool.ini");
    char buff[256];
    wsprintfA(buff, "%d", flgSoft);
    WritePrivateProfileStringA("GENERIC", "LEVEL", buff, ".\\ffxitool.ini");

    hr = g_pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &g_pD3DDevice);
    if (FAILED(hr)) {
        hr = g_pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &g_pD3DDevice);
        if (FAILED(hr)) {
            hr = g_pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_REF, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &g_pD3DDevice);
            if (FAILED(hr)) {
                g_pD3D->Release();
                g_pD3D = NULL;
                return FALSE;
            }
        }
    }
    g_pD3DDevice->GetDeviceCaps(&g_d3dCaps);
    g_bSetupOK = TRUE;
    return TRUE;
}

void CleanUpD3D(void)                               // 0x4018d0
{
    if (!g_bSetupOK) return;
    if (g_pD3DDevice) {
        g_pD3DDevice->Release();
        g_pD3DDevice = NULL;
    }
    if (g_pD3D) {
        g_pD3D->Release();
        g_pD3D = NULL;
    }
    g_bSetupOK = FALSE;
}

// =============================================================================
// Sound module (from old_src/Selenium.cpp, class-ified in ffxitool5)
// Original vtable layout:
//   [0] deleting dtor, [1] InitPlayback (0x4026A0/0x4027E0),
//   [2] FirstFill (0x4026C0/0x402800), [3] ReadData (0x401CE0/0x401E50),
//   [4] ThreadProc (0x401FB0/0x402180), [5] SaveWaveData (0x4029C0/0x402AF0)
// =============================================================================
class WaveBuffer
{
public:
    WaveBuffer();
    virtual ~WaveBuffer();

    virtual int InitPlayback() = 0;             // slot 1
    virtual int FirstFill() = 0;                // slot 2
    virtual int ReadData(char* buffer) = 0;     // slot 3
    virtual DWORD ThreadProc() = 0;             // slot 4
    virtual int SaveWaveData(HANDLE hFile) = 0; // slot 5

    BOOL Init(LPCSTR filename, const char* header); // 0x402410
    BOOL CrearImg();                                // 0x401920
    void Play() { if (m_pDSB) m_pDSB->Play(0, 0, DSBPLAY_LOOPING); } // 0x4019F0
    void Stop() { if (m_pDSB) m_pDSB->Stop(); }

    void decodeADPCMReset();                                // ADPCM state reset helper (not 0x402CE0; original inlines it in FirstFill_ADPCM 0x4026C0 and SaveWaveData_ADPCM 0x4029C0)
    void decodeADPCM(void* outbuff, const void* inbuff, int channels); // 0x401A10

    // fields (original offsets)
    int   m_raw;            // +0x04
    int   m_size;           // +0x08
    int   m_no;             // +0x0c
    int   m_channel;        // +0x10
    int   m_sample;         // +0x14
    int   m_loop;           // +0x18
    int   m_nazoLow;        // +0x1c
    int   m_nazoHigh;       // +0x20
    int   m_nani2;          // +0x24
    int   m_sps;            // +0x28
    int   m_nani1;          // +0x2c
    int   m_bps;            // +0x30
    WAVEFORMATEX m_wavefmt; // +0x34
    char  m_filename[256];  // +0x46
    IDirectSoundBuffer* m_pDSB;   // +0x148
    HANDLE m_hEvent;              // +0x14c
    HANDLE m_hThread;             // +0x150
    int    m_next;                // +0x154
    int    m_buffersize;          // +0x158
    int    m_sampleperwrite;      // +0x15c
    IDirectSoundNotify* m_lpDSN;  // +0x160
    int    m_abort;               // +0x164
    int    m_preR, m_prepreR, m_preL, m_prepreL; // +0x168..+0x174 (ADPCM state)
};

class WaveBufferADPCM : public WaveBuffer   // original vtable 0x430128, size 0x178
{
public:
    int InitPlayback();         // 0x4026A0
    int FirstFill();            // 0x4026C0
    int ReadData(char* buffer); // 0x401CE0
    DWORD ThreadProc();         // 0x401FB0
    int SaveWaveData(HANDLE hFile); // 0x4029C0
};

class WaveBufferPCM : public WaveBuffer     // original vtable 0x430140, size 0x168
{
public:
    int InitPlayback();         // 0x4027E0
    int FirstFill();            // 0x402800
    int ReadData(char* buffer); // 0x401E50
    DWORD ThreadProc();         // 0x402180
    int SaveWaveData(HANDLE hFile); // 0x402AF0
};

static DWORD WINAPI WaveThreadProc(LPVOID lpParameter)
{
    return ((WaveBuffer*)lpParameter)->ThreadProc();
}

WaveBuffer::WaveBuffer()
{
    m_raw = m_size = m_no = m_channel = m_sample = m_loop = 0;
    m_nazoLow = m_nazoHigh = m_nani2 = m_sps = m_nani1 = m_bps = 0;
    ZeroMemory(&m_wavefmt, sizeof(m_wavefmt));
    m_filename[0] = '\0';
    m_pDSB = NULL;
    m_hEvent = NULL;
    m_hThread = NULL;
    m_next = 0;
    m_buffersize = 0;
    m_sampleperwrite = 0;
    m_lpDSN = NULL;
    m_abort = 0;
    m_preR = m_prepreR = m_preL = m_prepreL = 0;
}

WaveBuffer::~WaveBuffer()
{
    CrearImg();
}

// 0x4014A0: DirectSound8 initialization (old_src/Selenium.cpp InitSound)
BOOL InitSoundDS(HWND hwnd)
{
    if (g_pDSD == NULL) {
        DirectSoundCreate8(NULL, &g_pDSD, NULL);
        if (g_pDSD) {
            g_pDSD->SetCooperativeLevel(hwnd, DSSCL_NORMAL);
            DSBUFFERDESC desc;
            ZeroMemory(&desc, sizeof(desc));
            desc.dwSize = sizeof(desc);
            desc.dwFlags = DSBCAPS_PRIMARYBUFFER;
            g_pDSD->CreateSoundBuffer(&desc, &g_pDSP, NULL);
            g_bDSOK = TRUE;
            return TRUE;
        }
    }
    return FALSE;
}

// 0x401540
void CleanUpDS(void)
{
    if (g_pDSP) { g_pDSP->Release(); g_pDSP = NULL; }
    if (g_pDSD) { g_pDSD->Release(); g_pDSD = NULL; }
    g_bDSOK = FALSE;
}

// 0x401920 (old_src CrearImg)
BOOL WaveBuffer::CrearImg()
{
    if (m_pDSB) m_pDSB->Stop();
    m_abort = 1;
    if (m_hThread && m_hEvent) {
        SetEvent(m_hEvent);
        WaitForSingleObject(m_hThread, 5000);
    }
    m_abort = 0;
    if (m_hEvent) { CloseHandle(m_hEvent); m_hEvent = NULL; }
    if (m_hThread) {
        TerminateThread(m_hThread, 0);
        CloseHandle(m_hThread);
        m_hThread = NULL;
    }
    if (m_lpDSN) { m_lpDSN->Release(); m_lpDSN = NULL; }
    if (m_pDSB) {
        m_pDSB->Stop();
        m_pDSB->Release();
        m_pDSB = NULL;
    }
    m_size = 0;
    return TRUE;
}

// ADPCM state reset helper (old_src decodeADPCMReset). Not 0x402CE0: 0x402CE0 is
// the WaveBuffer deleting destructor, and the original inlines this reset in
// FirstFill_ADPCM (0x4026C0) and SaveWaveData_ADPCM (0x4029C0).
void WaveBuffer::decodeADPCMReset()
{
    m_preR = m_prepreR = m_preL = m_prepreL = 0;
}

static inline int ClampADPCMSample(long val)
{
    if (val > 0x7fff) return 0x7fff;
    if (val < -0x8000) return -0x8000;
    return (int)val;
}

// 0x401A10 (old_src/Selenium.cpp decodeADPCM)
void WaveBuffer::decodeADPCM(void* outbuff, const void* inbuff, int channels)
{
    static const int Filter0[5] = { 0x0000, 0x00F0, 0x01CC, 0x0188, 0x01E8 };
    static const int Filter1[5] = { 0x0000, 0x0000, -0x00D0, -0x00DC, -0x00F0 };

    short* out = (short*)outbuff;
    const unsigned char* in = (const unsigned char*)inbuff;

    for (int j = 0; j < 8; j++) {
        unsigned char c = in[0x00];
        int Scale = 0x0C - (c & 0x0F);
        int Index = (c >> 4);
        if (Index < 5) {
            // right channel
            c = in[j + 1];
            int Val = (c & 0x0F);
            if (Val >= 8) Val -= 16;
            long tmp = ((long)Val << Scale) + ((long)m_preR * Filter0[Index] + (long)m_prepreR * Filter1[Index]) / 256;
            m_prepreR = m_preR;
            m_preR = ClampADPCMSample(tmp);
            out[j * 2 * channels + 0] = (short)m_preR;

            Val = (c >> 4);
            if (Val >= 8) Val -= 16;
            tmp = ((long)Val << Scale) + ((long)m_preR * Filter0[Index] + (long)m_prepreR * Filter1[Index]) / 256;
            m_prepreR = m_preR;
            m_preR = ClampADPCMSample(tmp);
            out[j * 2 * channels + channels] = (short)m_preR;

            if (channels == 2) {
                c = in[0x09];
                int ScaleL = 0x0C - (c & 0x0F);
                int IndexL = (c >> 4);
                c = in[j + 10];
                Val = (c & 0x0F);
                if (Val >= 8) Val -= 16;
                tmp = ((long)Val << ScaleL) + ((long)m_preL * Filter0[IndexL] + (long)m_prepreL * Filter1[IndexL]) / 256;
                m_prepreL = m_preL;
                m_preL = ClampADPCMSample(tmp);
                out[j * 4 + 1] = (short)m_preL;

                Val = (c >> 4);
                if (Val >= 8) Val -= 16;
                tmp = ((long)Val << ScaleL) + ((long)m_preL * Filter0[IndexL] + (long)m_prepreL * Filter1[IndexL]) / 256;
                m_prepreL = m_preL;
                m_preL = ClampADPCMSample(tmp);
                out[j * 4 + 3] = (short)m_preL;
            }
        }
    }
}

// 0x402410: parse 0x30-byte BGMStream/SeWave header and create DirectSound buffer/thread
BOOL WaveBuffer::Init(LPCSTR filename, const char* header)
{
    if (lstrcmpA(header, "BGMStream") == 0) {
        m_raw      = *(const int*)(header + 0x0c);
        m_size     = *(const int*)(header + 0x10);
        m_no       = *(const int*)(header + 0x14);
        m_sample   = *(const int*)(header + 0x18);
        m_loop     = *(const int*)(header + 0x1c);
        m_nazoLow  = *(const int*)(header + 0x20);
        m_nazoHigh = *(const int*)(header + 0x24);
        m_sps      = *(const int*)(header + 0x28);
        m_nani1    = (int)(signed char)header[0x2c];
        m_nani2    = (int)(signed char)header[0x2d];
        m_channel  = (int)(signed char)header[0x2e];
        m_bps      = (int)(signed char)header[0x2f];
    } else if (lstrcmpA(header, "SeWave") == 0) {
        m_size     = *(const int*)(header + 0x08);
        m_raw      = *(const int*)(header + 0x0c);
        m_no       = *(const int*)(header + 0x10);
        m_sample   = *(const int*)(header + 0x14);
        m_loop     = *(const int*)(header + 0x18);
        m_nazoLow  = *(const int*)(header + 0x1c);
        m_nazoHigh = *(const int*)(header + 0x20);
        m_sps      = *(const int*)(header + 0x24);
        m_nani1    = 0x7f;
        m_channel  = (int)(signed char)header[0x2a];
        m_nani2    = (int)(signed char)header[0x2b];
        m_bps      = (int)(signed char)header[0x2c];
    } else {
        return FALSE;
    }

    lstrcpyA(m_filename, filename);

    m_wavefmt.wFormatTag      = WAVE_FORMAT_PCM;
    m_wavefmt.nChannels       = (WORD)m_channel;
    m_wavefmt.nSamplesPerSec  = (DWORD)((m_nazoLow + m_nazoHigh) & 0x7fffffff);
    m_wavefmt.wBitsPerSample  = 16;
    m_wavefmt.nBlockAlign     = (WORD)((m_channel * 16) / 8);
    m_wavefmt.nAvgBytesPerSec = m_wavefmt.nSamplesPerSec * m_wavefmt.nBlockAlign;
    m_wavefmt.cbSize          = 0;

    InitPlayback();

    m_next = 0;
    m_abort = 0;

    DSBUFFERDESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_LOCSOFTWARE | DSBCAPS_CTRLPAN
                 | DSBCAPS_STICKYFOCUS | DSBCAPS_CTRLPOSITIONNOTIFY;
    desc.dwBufferBytes = m_buffersize;
    desc.lpwfxFormat = &m_wavefmt;
    desc.guid3DAlgorithm = DS3DALG_DEFAULT;

    if (!g_pDSD) return FALSE;
    if (FAILED(g_pDSD->CreateSoundBuffer(&desc, &m_pDSB, NULL))) return FALSE;

    char eventName[64];
    wsprintfA(eventName, "DSNEvent%x", this);
    m_hEvent = CreateEventA(NULL, TRUE, FALSE, eventName);

    if (m_pDSB->QueryInterface(IID_IDirectSoundNotify, (void**)&m_lpDSN) == DS_OK) {
        DSBPOSITIONNOTIFY pos[2];
        pos[0].dwOffset = 0;
        pos[0].hEventNotify = m_hEvent;
        pos[1].dwOffset = m_buffersize / 2;
        pos[1].hEventNotify = m_hEvent;
        m_lpDSN->SetNotificationPositions(2, pos);
    }

    FirstFill();
    ResetEvent(m_hEvent);
    DWORD tid = 0;
    m_hThread = CreateThread(NULL, 0, WaveThreadProc, this, 0, &tid);
    return TRUE;
}

// 0x4028F0: locate sound\win\se\seNNN\seNNNNNN.spw (tries sound5..sound0)
BOOL LoadSe(DWORD no, LPSTR filename)
{
    for (int i = 5; i >= 0; --i) {
        CHAR fname[256];
        if (i == 0)
            wsprintfA(fname, "%ssound\\win\\se\\se%03d\\se%06d.spw", g_ffxiDir, no / 1000, no);
        else
            wsprintfA(fname, "%ssound%d\\win\\se\\se%03d\\se%06d.spw", g_ffxiDir, i, no / 1000, no);
        HANDLE hFile = CreateFileA(fname, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hFile != INVALID_HANDLE_VALUE) {
            CloseHandle(hFile);
            lstrcpyA(filename, fname);
            return TRUE;
        }
    }
    return FALSE;
}

// 0x402BC0 (old_src/Selenium.cpp ImgLoad)
WaveBuffer* ImgLoad(LPCSTR fname)
{
    HANDLE hFile = CreateFileA(fname, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return NULL;
    DWORD dwSize = GetFileSize(hFile, NULL);
    if (dwSize < 0x31) {
        CloseHandle(hFile);
        return NULL;
    }
    char header[0x30];
    DWORD read = 0;
    ReadFile(hFile, header, 0x30, &read, NULL);
    CloseHandle(hFile);

    int raw = *(int*)(header + 0x0c);
    WaveBuffer* obj = NULL;
    if (raw == 0)      obj = new WaveBufferADPCM();
    else if (raw == 1) obj = new WaveBufferPCM();
    else               return NULL;

    if (!obj->Init(fname, header)) {
        delete obj;
        return NULL;
    }
    return obj;
}

// -----------------------------------------------------------------------------
// ADPCM wave buffer virtual methods
// -----------------------------------------------------------------------------
int WaveBufferADPCM::InitPlayback()                 // 0x4026A0
{
    m_buffersize = (int)(unsigned short)m_wavefmt.nBlockAlign << 15;
    m_sampleperwrite = 0x400;
    return 1;
}

int WaveBufferADPCM::ReadData(char* buffer)         // 0x401CE0
{
    HANDLE hFile = CreateFileA(m_filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;

    int channels = (int)m_wavefmt.nChannels;
    DWORD read = 0;
    int readed = 0;

    SetFilePointer(hFile, 0x30 + channels * m_next * 9, NULL, FILE_BEGIN);
    if (m_next + m_sampleperwrite < m_sample) {
        ReadFile(hFile, buffer, channels * m_sampleperwrite * 9, &read, NULL);
        m_next += m_sampleperwrite;
        readed = m_sampleperwrite;
    } else {
        int readsample = m_sample - m_next;
        if (readsample > 0)
            ReadFile(hFile, buffer, channels * readsample * 9, &read, NULL);
        readed = readsample;
        m_next += readed;
        if (m_loop >= 0) {
            while (readed < m_sampleperwrite) {
                m_next = m_loop;
                readsample = m_sampleperwrite - readed;
                if (m_loop + readsample > m_sample) readsample = m_sample - m_loop;
                SetFilePointer(hFile, 0x30 + channels * m_next * 9, NULL, FILE_BEGIN);
                ReadFile(hFile, buffer + readed * 9 * channels, 9 * readsample * channels, &read, NULL);
                readed += readsample;
                m_next += readsample;
            }
        }
    }
    CloseHandle(hFile);
    return readed;
}

int WaveBufferADPCM::FirstFill()                    // 0x4026C0
{
    char* buffer = new char[655360];
    int readed = ReadData(buffer);
    void* dat = NULL; void* dat2 = NULL;
    DWORD sz = 0, sz2 = 0;
    if (m_pDSB) {
        m_pDSB->Lock(0, m_buffersize / 2, &dat, &sz, &dat2, &sz2, 0);
        for (int i = 0; i < m_sampleperwrite; i++) {
            if (i < readed)
                decodeADPCM(&((short*)dat)[i * 16 * m_wavefmt.nChannels],
                            &buffer[i * 9 * m_wavefmt.nChannels], m_wavefmt.nChannels);
            else
                ZeroMemory(&((short*)dat)[i * 16 * m_wavefmt.nChannels], 32 * m_wavefmt.nChannels);
        }
        m_pDSB->Unlock(dat, sz, dat2, sz2);
    }
    delete[] buffer;
    return 1;
}

DWORD WaveBufferADPCM::ThreadProc()                 // 0x401FB0
{
    char* buffer = new char[368640];
    int idle = 0;
    int flg = 1;
    WaitForSingleObject(m_hEvent, INFINITE);
    if (m_abort) { delete[] buffer; return 0; }

    while (true) {
        ResetEvent(m_hEvent);
        int readed = ReadData(buffer);

        void* dat = NULL; void* dat2 = NULL;
        DWORD sz = 0, sz2 = 0;
        int lockOffset = (flg == 0) ? 0 : (m_buffersize / 2);
        m_pDSB->Lock(lockOffset, m_buffersize / 2, &dat, &sz, &dat2, &sz2, 0);
        for (int i = 0; i < m_sampleperwrite; i++) {
            if (i < readed)
                decodeADPCM(&((short*)dat)[i * 16 * m_wavefmt.nChannels],
                            &buffer[i * 9 * m_wavefmt.nChannels], m_wavefmt.nChannels);
            else
                ZeroMemory(&((short*)dat)[i * 16 * m_wavefmt.nChannels], 32 * m_wavefmt.nChannels);
        }
        m_pDSB->Unlock(dat, sz, dat2, sz2);

        flg = !flg;
        if (readed == 0) {
            if (5 < idle) { delete[] buffer; return 0; }
            if (idle == 2) m_pDSB->Stop();
            idle++;
        }

        WaitForSingleObject(m_hEvent, INFINITE);
        if (m_abort) break;
    }
    delete[] buffer;
    return 0;
}

int WaveBufferADPCM::SaveWaveData(HANDLE hFile)     // 0x4029C0
{
    HANDLE hFile2 = CreateFileA(m_filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile2 == INVALID_HANDLE_VALUE) return 0;
    SetFilePointer(hFile2, 0x30, NULL, FILE_BEGIN);

    DWORD written = 0;
    DWORD outSize = (DWORD)m_wavefmt.nBlockAlign * m_sample * 0x10;
    WriteFile(hFile, &outSize, 4, &written, NULL);

    DWORD bytesPerWrite = (DWORD)m_wavefmt.nChannels << 5;
    decodeADPCMReset();
    int channels = (int)m_wavefmt.nChannels;
    int blocks = (m_size - 0x30) / (channels * 9);
    for (int i = 0; i < blocks; i++) {
        unsigned char inbuf[32];
        short outbuf[64];
        DWORD read = 0;
        ReadFile(hFile2, inbuf, channels * 9, &read, NULL);
        decodeADPCM(outbuf, inbuf, channels);
        WriteFile(hFile, outbuf, bytesPerWrite, &written, NULL);
    }
    CloseHandle(hFile2);
    return 1;
}

// -----------------------------------------------------------------------------
// PCM wave buffer virtual methods
// -----------------------------------------------------------------------------
int WaveBufferPCM::InitPlayback()                   // 0x4027E0
{
    m_buffersize = (int)(unsigned short)m_wavefmt.nBlockAlign << 16;
    m_sampleperwrite = 0x8000;
    return 1;
}

int WaveBufferPCM::ReadData(char* buffer)           // 0x401E50
{
    HANDLE hFile = CreateFileA(m_filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;

    int blockAlign = (int)m_wavefmt.nBlockAlign;
    DWORD read = 0;
    int readed = 0;

    SetFilePointer(hFile, 0x30 + blockAlign * m_next, NULL, FILE_BEGIN);
    if (m_next + m_sampleperwrite < m_sample) {
        ReadFile(hFile, buffer, blockAlign * m_sampleperwrite, &read, NULL);
        m_next += m_sampleperwrite;
        readed = m_sampleperwrite;
    } else {
        int readsample = m_sample - m_next;
        if (readsample > 0)
            ReadFile(hFile, buffer, blockAlign * readsample, &read, NULL);
        readed = readsample;
        m_next += readed;
        if (m_loop >= 0) {
            while (readed < m_sampleperwrite) {
                m_next = m_loop;
                readsample = m_sampleperwrite - readed;
                if (m_loop + readsample > m_sample) readsample = m_sample - m_loop;
                SetFilePointer(hFile, 0x30 + blockAlign * m_next, NULL, FILE_BEGIN);
                ReadFile(hFile, buffer + readed * blockAlign, readsample * blockAlign, &read, NULL);
                readed += readsample;
                m_next += readsample;
            }
        }
    }
    CloseHandle(hFile);
    return readed;
}

int WaveBufferPCM::FirstFill()                      // 0x402800
{
    char* buffer = new char[655360];
    int readed = ReadData(buffer);
    void* dat = NULL; void* dat2 = NULL;
    DWORD sz = 0, sz2 = 0;
    if (m_pDSB) {
        m_pDSB->Lock(0, m_buffersize / 2, &dat, &sz, &dat2, &sz2, 0);
        if (readed > 0)
            CopyMemory(dat, buffer, readed * m_wavefmt.nBlockAlign);
        if (m_sampleperwrite > readed)
            ZeroMemory((char*)dat + readed * m_wavefmt.nBlockAlign,
                       (m_sampleperwrite - readed) * m_wavefmt.nBlockAlign);
        m_pDSB->Unlock(dat, sz, dat2, sz2);
    }
    delete[] buffer;
    return 1;
}

DWORD WaveBufferPCM::ThreadProc()                   // 0x402180
{
    char* buffer = new char[368640];
    int idle = 0;
    int flg = 1;
    WaitForSingleObject(m_hEvent, INFINITE);
    if (m_abort) { delete[] buffer; return 0; }

    while (true) {
        ResetEvent(m_hEvent);
        int readed = ReadData(buffer);

        void* dat = NULL; void* dat2 = NULL;
        DWORD sz = 0, sz2 = 0;
        int lockOffset = (flg == 0) ? 0 : (m_buffersize / 2);
        m_pDSB->Lock(lockOffset, m_buffersize / 2, &dat, &sz, &dat2, &sz2, 0);
        if (readed > 0)
            CopyMemory(dat, buffer, readed * m_wavefmt.nBlockAlign);
        if (m_sampleperwrite > readed)
            ZeroMemory((char*)dat + readed * m_wavefmt.nBlockAlign,
                       (m_sampleperwrite - readed) * m_wavefmt.nBlockAlign);
        m_pDSB->Unlock(dat, sz, dat2, sz2);

        flg = !flg;
        if (readed == 0) {
            if (5 < idle) { delete[] buffer; return 0; }
            if (idle == 2) m_pDSB->Stop();
            idle++;
        }

        WaitForSingleObject(m_hEvent, INFINITE);
        if (m_abort) break;
    }
    delete[] buffer;
    return 0;
}

int WaveBufferPCM::SaveWaveData(HANDLE hFile)       // 0x402AF0
{
    HANDLE hFile2 = CreateFileA(m_filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile2 == INVALID_HANDLE_VALUE) return 0;
    SetFilePointer(hFile2, 0x30, NULL, FILE_BEGIN);

    DWORD written = 0;
    DWORD outSize = (DWORD)m_wavefmt.nBlockAlign * m_sample;
    WriteFile(hFile, &outSize, 4, &written, NULL);
    BYTE* buf = new BYTE[outSize];
    ReadFile(hFile2, buf, outSize, &written, NULL);
    WriteFile(hFile, buf, outSize, &written, NULL);
    delete[] buf;
    CloseHandle(hFile2);
    return 1;
}

// =============================================================================
// Texture cache / effect element classes
// =============================================================================
BOOL RegisterTextureChunk(BYTE* payload);

static IDirect3DTexture9* FindCachedTexture(const void* id16)
{
    for (int i = 0; i < g_texCount; i++) {
        if (memcmp(id16, g_texCache[i].id, 16) == 0)
            return g_texCache[i].pTex;
    }
    // Lazy fallback: image chunks from the shared DAT (e.g. hit effects).
    if (g_sharedReady && g_sharedFile.pdat && g_sharedFile.dwSize >= 16) {
        BYTE* pdat = g_sharedFile.pdat;
        BYTE* end = pdat + g_sharedFile.dwSize;
        BYTE* p = pdat;
        while (p + 16 <= end) {
            DWORD flags = *(DWORD*)(p + 4);
            if ((flags & 0x7f) == 0x20 && memcmp((BYTE*)p + 0x11, id16, 16) == 0) {
                int before = g_texCount;
                if (RegisterTextureChunk(p + 0x10) && g_texCount > before)
                    return g_texCache[g_texCount - 1].pTex;
                break;
            }
            DWORD nxt = (flags >> 7) & 0x7ffff;
            if (nxt == 0) break;
            BYTE* p2 = p + nxt * 16;
            if (p2 <= p || p2 >= end) break;
            p = p2;
        }
    }
    return NULL;
}

// 0x402DF0: register a DAT chunk of type 0x20 into the global texture cache.
// Parameter is the chunk payload (chunk + 0x10): IMGINFO { BYTE flg; char id[16]; ... }
BOOL RegisterTextureChunk(BYTE* payload)
{
    if (g_texCount >= MAX_TEXTURES) return FALSE;
    TexCacheEntry& e = g_texCache[g_texCount];
    memcpy(e.id, payload + 1, 16);
    e.used = 0;
    e.pTex = CreatTex((LPSTR)(payload + 0x11));
    if (!e.pTex) return FALSE;
    g_texCount++;
    return TRUE;
}

// 0x4034E0: channel-wise ARGB multiply with /128 saturation
DWORD MulColorARGB(DWORD a, DWORD b)
{
    DWORD blue  = ((a & 0xff) * (b & 0xff)) >> 7;
    if (blue > 0xff) blue = 0xff;
    DWORD green = (((a >> 8) & 0xff) * ((b >> 8) & 0xff)) >> 7;
    if (green > 0xff) green = 0xff;
    DWORD red   = (((a >> 16) & 0xff) * ((b >> 16) & 0xff)) >> 7;
    if (red > 0xff) red = 0xff;
    DWORD alpha = (((a >> 24) & 0xff) * ((b >> 24) & 0xff)) >> 7;
    if (alpha > 0xff) alpha = 0xff;
    return (alpha << 24) | (red << 16) | (green << 8) | blue;
}

// 0x403940: piecewise linear keyframe interpolation. Table is float pairs
// (time, value) terminated by time == 1.0f.
float InterpKeyframe(const float* key, float t)
{
    if (t <= 1.0f) {
        if (t < 0.0f) t = 0.0f;
    } else {
        t = 1.0f;
    }
    const float* p = key;
    const float* prev = key + 1;
    float first = *p;
    while (first != 1.0f) {
        if (t == *p) break;
        if (*p <= t && t <= p[2]) {
            return (t - *p) * (p[3] - *prev) / (p[2] - *p) + *prev;
        }
        prev = p + 3;
        p += 2;
        first = *p;
    }
    return *prev;
}

// -----------------------------------------------------------------------------
// Effect element base / derived classes (original vtables 0x4301DC/0x4301EC/0x430204)
// -----------------------------------------------------------------------------
class EffectElement
{
public:
    EffectElement() : m_color(0x80808080), m_uvU(0.0f), m_uvV(0.0f), m_child(NULL) {}
    virtual ~EffectElement() {}
    virtual BOOL Setup(BYTE* chunk) = 0;
    virtual BOOL Draw(float t) = 0;
    virtual BOOL ReleaseChild() { return TRUE; }

    void SwapRedBlue(DWORD c);  // 0x402F20
    void SetAlpha(float f);     // 0x402E60
    void SetBlue(float f);      // 0x402E90
    void SetGreen(float f);     // 0x402EC0
    void SetRed(float f);       // 0x402EF0

    DWORD m_color;      // +0x08 (ARGB)
    float m_uvU, m_uvV; // +0x0c, +0x10
    IUnknown* m_child;  // +0x14 (released by 0x404060)
};

void EffectElement::SwapRedBlue(DWORD c)
{
    m_color = ((c >> 16) & 0xff) | ((c & 0xff) << 16) | (c & 0xff00) | (m_color & 0xff000000);
}
void EffectElement::SetAlpha(float f) { m_color = (m_color & 0x00ffffff) | (((DWORD)(int)(f * 255.0f) & 0xff) << 24); }
void EffectElement::SetBlue(float f)  { m_color = (m_color & 0xffffff00) | ((DWORD)(int)(f * 255.0f) & 0xff); }
void EffectElement::SetGreen(float f) { m_color = (m_color & 0xffff00ff) | (((DWORD)(int)(f * 255.0f) & 0xff) << 8); }
void EffectElement::SetRed(float f)   { m_color = (m_color & 0xff00ffff) | (((DWORD)(int)(f * 255.0f) & 0xff) << 16); }

// ---- class A: textured mesh with indexed vertex groups (vtable 0x430204) -----
class EffectElementA : public EffectElement
{
public:
    EffectElementA() : m_field28(0), m_vertexCount(0), m_numTex(0), m_numGroups(0),
                       m_vertices(NULL), m_pVB(NULL)
    {
        m_counts[0] = m_counts[1] = m_counts[2] = m_counts[3] = 0;
        for (int i = 0; i < 8; i++) m_textures[i] = NULL;
    }
    virtual ~EffectElementA()
    {
        if (m_pVB) { m_pVB->Release(); m_pVB = NULL; }
    }
    virtual BOOL Setup(BYTE* chunk);    // 0x403C80
    virtual BOOL Draw(float t);         // 0x403E20
    virtual BOOL ReleaseChild();        // 0x404060

    DWORD m_field28;       // +0x28
    int   m_vertexCount;   // +0x2c
    int   m_numTex;        // +0x30
    int   m_numGroups;     // +0x34
    int   m_counts[4];     // +0x38
    D3DTEXVERTEX* m_vertices; // +0x48
    IDirect3DTexture9* m_textures[8]; // +0x18
    IDirect3DVertexBuffer9* m_pVB;    // +0x14
};

BOOL EffectElementA::Setup(BYTE* chunk)             // 0x403C80
{
    m_field28 = *(DWORD*)(chunk + 0x10);
    m_numTex = (int)*(signed char*)(chunk + 0x14);
    m_numGroups = (int)*(signed char*)(chunk + 0x15);
    m_vertexCount = (int)*(short*)(chunk + 0x16) * 3;

    int sum = 0;
    for (int i = 0; i < 4; i++) {
        if (m_numTex + m_numGroups <= i) break;
        short c = *(short*)(chunk + 0x16 + i * 2);
        sum += c;
        m_counts[i] = (int)c;
    }
    if (m_vertexCount != sum * 3) {
        LogAppend("%4.4s: data missmatch. l=%d tnum=%d colnum=%d numVer=%d \r\n",
                  (char*)chunk, m_field28, m_numTex, m_numGroups, m_vertexCount);
    }

    int local_c = 0x1e;
    for (int i = 0; i < m_numTex && i < 8; i++) {
        if (i == 0) { /* keep local_c start */ }
        m_textures[i] = FindCachedTexture(chunk + local_c);
        local_c += 0x10;
    }
    m_vertices = (D3DTEXVERTEX*)(chunk + local_c);

    int totalBytes = m_vertexCount * 0x24;
    if (SUCCEEDED(g_pD3DDevice->CreateVertexBuffer(totalBytes, 0, D3DFVF_TEXVERTEX, D3DPOOL_MANAGED, &m_pVB, NULL))) {
        void* pData = NULL;
        if (SUCCEEDED(m_pVB->Lock(0, 0, &pData, 0))) {
            CopyMemory(pData, m_vertices, totalBytes);
            m_pVB->Unlock();
        }
    }
    return TRUE;
}

BOOL EffectElementA::ReleaseChild()                 // 0x404060
{
    if (m_child) { m_child->Release(); m_child = NULL; }
    return TRUE;
}

BOOL EffectElementA::Draw(float t)                  // 0x403E20
{
    (void)t;
    if (!m_vertices) return FALSE;

    g_pD3DDevice->SetFVF(D3DFVF_TEXVERTEX);
    int count = m_vertexCount;
    D3DTEXVERTEX* temp = new D3DTEXVERTEX[count + 0x32];
    CopyMemory(temp, m_vertices, count * sizeof(D3DTEXVERTEX));

    if (m_color != 0x80808080) {
        for (int i = 0; i < count; i++) {
            temp[i].color = MulColorARGB(temp[i].color, m_color);
            temp[i].tu += m_uvU;
            temp[i].tv += m_uvV;
        }
    }

    int v = 0;
    int drawnGroups = 0;
    if (m_numTex > 0) {
        for (int i = 0; i < m_numTex && i < 8; i++) {
            g_pD3DDevice->SetTexture(0, m_textures[i]);
            int cnt = m_counts[i];
            g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, cnt, temp + v * 3, 0x24);
            v += 1 + cnt;
            drawnGroups++;
        }
    }
    if (m_numGroups != 0) {
        g_pD3DDevice->SetTexture(0, NULL);
    }
    for (int k = 0; k < m_numGroups; k++) {
        int ci = drawnGroups + k;
        if (ci >= 4 || ci >= 4) break;
        int cnt = m_counts[ci];
        g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, cnt, temp + v * 3, 0x24);
        v += 1 + cnt;
    }
    delete[] temp;
    return TRUE;
}

// ---- class B: LOD mesh (vtable 0x4301DC) ------------------------------------
class EffectElementB : public EffectElement
{
public:
    EffectElementB() : m_chunk(NULL), m_w28(0), m_numLod(0), m_w2c(0), m_w2e(0), m_pTex(NULL) {}
    virtual BOOL Setup(BYTE* chunk);    // 0x402FA0
    virtual BOOL Draw(float t);         // 0x403030

    BYTE* m_chunk;     // +0x4c
    WORD  m_w28;       // +0x28
    WORD  m_numLod;    // +0x2a
    WORD  m_w2c;       // +0x2c
    WORD  m_w2e;       // +0x2e
    IDirect3DTexture9* m_pTex; // +0x18
};

BOOL EffectElementB::Setup(BYTE* chunk)             // 0x402FA0
{
    m_chunk = chunk;
    m_w28    = *(WORD*)(chunk + 0x10);
    m_numLod = *(WORD*)(chunk + 0x12);
    m_w2c    = *(WORD*)(chunk + 0x14);
    m_w2e    = *(WORD*)(chunk + 0x16);
    m_pTex   = FindCachedTexture(chunk + 0x18);
    return TRUE;
}

BOOL EffectElementB::Draw(float t)                  // 0x403030
{
    if (!m_chunk) return FALSE;

    g_pD3DDevice->SetTexture(0, m_pTex);
    g_pD3DDevice->SetFVF(FVF_SIMPLE);

    BYTE* block = m_chunk + 0x28;
    int lodCount = (int)m_numLod;
    int sel = 0;
    if (lodCount > 0) {
        while ((float)sel / (float)lodCount < t) {
            int c = (int)*(short*)(block + 2);
            sel++;
            block += 4 + c * 0x90;
            if (lodCount <= sel) return TRUE;
        }
        int count = (int)*(short*)(block + 2);
        int numVerts = count * 6;
        BYTE* raw = new BYTE[count * 0x90];
        CopyMemory(raw, block + 4, count * 0x90);
        SimpleVertex* v = (SimpleVertex*)raw;
        for (int i = 0; i < numVerts; i++) {
            v[i].color = MulColorARGB(v[i].color, m_color);
            v[i].u += m_uvU;
            v[i].v += m_uvV;
        }
        g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, count * 2, raw, sizeof(SimpleVertex));
        delete[] raw;
    }
    return TRUE;
}

// ---- class C: interpolated triangle list (vtable 0x4301EC) ------------------
class EffectElementC : public EffectElement
{
public:
    EffectElementC() : m_chunk(NULL), m_chunkSize(0), m_w28(0), m_w2a(0), m_w2c(0), m_w2e(0),
                       m_colors(NULL), m_indices(NULL), m_uvs(NULL), m_triCount(0),
                       m_posA(NULL), m_posB(NULL), m_pTex(NULL) {}
    virtual BOOL Setup(BYTE* chunk);    // 0x403580
    virtual BOOL Draw(float t);         // 0x403650
    virtual BOOL ReleaseChild() { return TRUE; } // 0x403780

    BYTE*  m_chunk;     // +0x24
    int    m_chunkSize; // DATHEAD.next * 16 (for safety bounds check)
    WORD   m_w28;       // +0x28
    WORD   m_w2a;       // +0x2a
    WORD   m_w2c;       // +0x2c
    WORD   m_w2e;       // +0x2e
    DWORD* m_colors;    // +0x30
    WORD*  m_indices;   // +0x34
    float* m_uvs;       // +0x38
    WORD   m_triCount;  // +0x3c
    float* m_posA;      // +0x40
    float* m_posB;      // +0x44
    IDirect3DTexture9* m_pTex; // +0x14
};

BOOL EffectElementC::Setup(BYTE* chunk)             // 0x403580
{
    m_chunk = chunk;
    m_chunkSize = (int)(((*(DWORD*)(chunk + 4) >> 7) & 0x7ffff) * 16);
    m_w28 = *(WORD*)(chunk + 0x10);
    m_w2a = *(WORD*)(chunk + 0x12);
    m_w2c = *(WORD*)(chunk + 0x14);
    m_w2e = *(WORD*)(chunk + 0x16);

    DWORD d18 = *(DWORD*)(chunk + 0x18);
    m_triCount = *(WORD*)(chunk + 0x1a);
    DWORD d1c = *(DWORD*)(chunk + 0x1c);
    short s1e = *(short*)(chunk + 0x1e);

    m_indices = (WORD*)(chunk + 0x10 + (short)d18);
    m_colors  = (DWORD*)(chunk + 0x10 + (short)d1c);
    m_uvs     = (float*)(chunk + 0x10 + s1e);

    m_pTex = FindCachedTexture(chunk + 0x20);

    m_posA = (float*)(chunk + 0x30);
    m_posB = (float*)(chunk + ((int)m_w2c + 3) * 16);
    return TRUE;
}

BOOL EffectElementC::Draw(float t)                  // 0x403650
{
    if (!m_chunk) return FALSE;

    g_pD3DDevice->SetTexture(0, m_pTex);
    g_pD3DDevice->SetFVF(FVF_SIMPLE);

    int numVerts = (int)m_triCount * 3;
    SimpleVertex* buf = new SimpleVertex[numVerts];
    ZeroMemory(buf, sizeof(SimpleVertex) * numVerts);

    // Safety bounds: the original binary assumes the 2008-era type-0x1F
    // layout. Newer FFXI data can contain indices outside the loaded file
    // (the original ffxitool5.exe also crashes with C0000005 there), so skip
    // such vertices instead of faulting.
    const BYTE* fileStart = g_effectFile.pdat;
    const BYTE* fileEnd   = (fileStart ? fileStart + g_effectFile.dwSize : NULL);
#define IN_FILE_RANGE(ptr, size) (fileStart != NULL && \
        (const BYTE*)(ptr) >= fileStart && (const BYTE*)(ptr) + (size) <= fileEnd && \
        (const BYTE*)(ptr) + (size) >= (const BYTE*)(ptr))
    for (int i = 0; i < numVerts; i++) {
        if (!IN_FILE_RANGE(m_indices + i, 2)) continue;
        int idx = (int)m_indices[i];
        const float* a = m_posA + idx * 3;
        const float* b = m_posB + idx * 3;
        if (!IN_FILE_RANGE(a, 12) || !IN_FILE_RANGE(b, 12)) continue;
        if (!IN_FILE_RANGE(m_colors + i, 4) || !IN_FILE_RANGE(m_uvs + i * 2, 8)) continue;
        buf[i].x = a[0] + (b[0] - a[0]) * t;
        buf[i].y = a[1] + (b[1] - a[1]) * t;
        buf[i].z = a[2] + (b[2] - a[2]) * t;
        buf[i].u = m_uvs[i * 2 + 0] + m_uvU;
        buf[i].v = m_uvs[i * 2 + 1] + m_uvV;
        buf[i].color = MulColorARGB(m_colors[i], m_color);
    }
#undef IN_FILE_RANGE
    g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (int)m_triCount, buf, sizeof(SimpleVertex));
    delete[] buf;
    return TRUE;
}

// =============================================================================
// Effect parsing / particle system / rendering
// =============================================================================
static void ClearParticles(EffectGroup* g)
{
    for (int i = 0; i < g->particleCount; i++) {
        delete g->particles[i];
        g->particles[i] = NULL;
    }
    g->particleCount = 0;
}

// 0x403A00: free particles and element object of a group
static BOOL FreeGroupData(EffectGroup* g)
{
    ClearParticles(g);
    if (g->element) {
        g->element->ReleaseChild();
        delete g->element;
        g->element = NULL;
    }
    return TRUE;
}

// 0x405990: recursive effect free
static BOOL FreeEffect(Effect* e)
{
    if (e->groupCount > 0) {
        for (int i = 0; i < e->groupCount; i++) {
            EffectGroup* g = e->groups[i];
            if (g) { FreeGroupData(g); delete g; }
            e->groups[i] = NULL;
        }
    }
    e->groupCount = 0;

    if (e->subCount > 0) {
        for (int i = 0; i < e->subCount; i++) {
            Effect* sub = e->subEffects[i];
            if (sub) { FreeEffect(sub); delete sub; }
            e->subEffects[i] = NULL;
        }
    }
    e->subCount = 0;

    if (e->soundCount > 0) {
        for (int i = 0; i < e->soundCount; i++) {
            SoundElement* s = e->sounds[i];
            if (s) {
                if (s->wave) { s->wave->CrearImg(); delete s->wave; s->wave = NULL; }
                delete s;
            }
            e->sounds[i] = NULL;
        }
    }
    e->soundCount = 0;
    e->mainChunk = NULL;
    return TRUE;
}

// 0x403A70: initialize Effect from the 'main' chunk header
static BOOL SetupMainChunk(Effect* e, BYTE* chunk)
{
    e->mainChunk = chunk;
    e->table04   = chunk + *(DWORD*)(chunk + 0x20);
    e->timeline  = chunk + *(DWORD*)(chunk + 0x24);
    e->table0c   = chunk + *(DWORD*)(chunk + 0x28);
    e->mainValue = *(int*)(chunk + 0x2c);
    e->eventTime = 0;
    e->frame     = 0;
    e->groupCount = 0;
    e->subCount   = 0;
    e->soundCount = 0;
    return TRUE;
}

// 0x403AC0: find chunk type 7 with the given 4CC id (WinMain passes 'main')
static BOOL FindMainChunk(Effect* e, FFXIFile* file, DWORD id)
{
    if (!file->pdat || file->dwSize == 0) return FALSE;
    BYTE* p = file->pdat;
    DWORD flags = *(DWORD*)(p + 4);
    DWORD next = (flags >> 7) & 0x7ffff;
    if (next != 0 && file->dwSize >= next * 16 && (flags & 0x7f) == 1) {
        file->pData = p;
        while (true) {
            DWORD chunkFlags = *(DWORD*)(p + 4);
            DWORD chunkId = *(DWORD*)p;
            if ((chunkFlags & 0x7f) == 7 && chunkId == id) {
                e->file = file;
                return SetupMainChunk(e, p);
            }
            if (!file->pData) break;
            DWORD nxt = (*(DWORD*)(file->pData + 4) >> 7) & 0x7ffff;
            if (nxt == 0) break;
            BYTE* p2 = file->pData + nxt * 16;
            if (p2 >= file->pdat + file->dwSize) break;
            file->pData = p2;
            p = p2;
        }
    }
    if (g_sharedReady && file != &g_sharedFile) {
        DATHEAD* sub = g_sharedFile.FindChunk(id, 7);
        if (sub) {
            e->file = &g_sharedFile;
            return SetupMainChunk(e, (BYTE*)sub);
        }
    }
    return FALSE;
}

// 0x403B90
static void SpawnSubEffect(Effect* e, int param, int id)
{
    (void)param;
    if (!e || e->subCount >= MAX_EFFECT_CHILDREN) return;
    Effect* sub = new Effect();
    ZeroMemory(sub, sizeof(Effect));
    e->subEffects[e->subCount++] = sub;
    FindMainChunk(sub, e->file, (DWORD)id);
}

// Enumerate all type-7 timeline chunks in the loaded DAT as selectable
// schedules (AltanaView-style; names vary: main, mai0, sub0, tgt0, ...).
static bool IsTargetScheduleName(const char* nm)
{
    return strncmp(nm, "tgt", 3) == 0 || strncmp(nm, "trg", 3) == 0 ||
           strncmp(nm, "trs", 3) == 0 || strncmp(nm, "tar", 3) == 0;
}

static void EnumerateSchedules(FFXIFile* file)
{
    g_scheduleCount = 0;
    if (!file || !file->pdat || file->dwSize < 16) return;
    BYTE* pdat = file->pdat;
    BYTE* end  = pdat + file->dwSize;
    BYTE* p = pdat;
    while (p + 16 <= end) {
        DWORD flags = *(DWORD*)(p + 4);
        if ((flags & 0x7f) == 7) {
            const char* nm = (const char*)p;
            bool dup = false;
            for (int i = 0; i < g_scheduleCount; i++) {
                if (memcmp(g_schedules[i], nm, 4) == 0) { dup = true; break; }
            }
            if (!dup && g_scheduleCount < MAX_SCHEDULES) {
                memcpy(g_schedules[g_scheduleCount], nm, 4);
                g_schedules[g_scheduleCount][4] = '\0';
                g_scheduleCount++;
            }
        }
        DWORD nxt = (flags >> 7) & 0x7ffff;
        if (nxt == 0) break;
        BYTE* p2 = p + nxt * 16;
        if (p2 <= p || p2 >= end) break;
        p = p2;
    }
}

static void ChooseDefaultSchedule(void)
{
    bool found = false;
    if (g_selectedSchedule[0] != '\0') {
        for (int i = 0; i < g_scheduleCount; i++) {
            if (memcmp(g_schedules[i], g_selectedSchedule, 4) == 0) { found = true; break; }
        }
    }
    if (found) return;
    g_selectedSchedule[0] = '\0';
    if (g_scheduleCount == 0) return;
    int pick = -1;
    for (int i = 0; i < g_scheduleCount && pick < 0; i++)
        if (IsTargetScheduleName(g_schedules[i])) pick = i;
    for (int i = 0; i < g_scheduleCount && pick < 0; i++)
        if (memcmp(g_schedules[i], "main", 4) == 0) pick = i;
    if (pick < 0) pick = 0;
    lstrcpynA(g_selectedSchedule, g_schedules[pick], 5);
}

static void RefreshScheduleCombo(void)
{
    if (!g_hwndSchedule) return;
    g_panelUpdating = true;
    SendMessageA(g_hwndSchedule, CB_RESETCONTENT, 0, 0);
    int sel = 0;
    for (int i = 0; i < g_scheduleCount; i++) {
        SendMessageA(g_hwndSchedule, CB_ADDSTRING, 0, (LPARAM)g_schedules[i]);
        if (memcmp(g_schedules[i], g_selectedSchedule, 4) == 0) sel = i;
    }
    if (g_scheduleCount > 0) SendMessageA(g_hwndSchedule, CB_SETCURSEL, (WPARAM)sel, 0);
    g_panelUpdating = false;
}

// 0x403790: load sound .spw for the sound element
static BOOL InitSoundElement(SoundElement* s, BYTE* chunk)
{
    s->chunk = chunk;
    s->curTime = 0;
    DWORD no = *(DWORD*)(chunk + 0x18);
    s->soundNo = no;
    char fname[256];
    if (LoadSe(no, fname)) {
        WaveBuffer* w = ImgLoad(fname);
        s->wave = w;
    }
    return TRUE;
}

// 0x403800: find chunk type 0x3d and init sound element
static BOOL ParseSoundElement(SoundElement* s, FFXIFile* file, int id)
{
    if (!file->pdat || file->dwSize == 0) return FALSE;
    DWORD flags = *(DWORD*)(file->pdat + 4);
    if (((flags & 0x7f) != 1) || (((flags >> 7) & 0x7ffff) == 0) ||
        (((flags >> 7) & 0x7ffff) * 16 > file->dwSize)) return FALSE;
    FFXIFile* used = NULL;
    DATHEAD* chunk = FindChunkFallback(file, (DWORD)id, 0x3d, &used);
    if (!chunk) return FALSE;
    s->file = used ? used : file;
    return InitSoundElement(s, (BYTE*)chunk);
}

// 0x403BE0
static void SpawnSoundElement(Effect* e, int maxTime, int id)
{
    if (!e || e->soundCount >= MAX_EFFECT_CHILDREN) return;
    SoundElement* s = new SoundElement();
    ZeroMemory(s, sizeof(SoundElement));
    s->maxTime = maxTime;
    e->sounds[e->soundCount++] = s;
    ParseSoundElement(s, e->file, id);
}

// 0x4046D0: find type-5 chunk and parse it into a group object
static BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id);

// 0x4041B0: parse the 4 subchunk lists of a type-5 effect group chunk
static BOOL ParseEffectGroupChunk(EffectGroup* g, BYTE* chunk)
{
    g->chunk = chunk;
    g->list1 = chunk + *(DWORD*)(chunk + 0x80);
    g->list2 = chunk + *(DWORD*)(chunk + 0x84);
    g->list3 = chunk + *(DWORD*)(chunk + 0x88);
    g->list4 = chunk + *(DWORD*)(chunk + 0x8c);
    g->curFrame = 0;
    g->particleLife = 0;
    g->element = NULL;
    g->particleCount = 0;
    g->spawnCounter = 0;
    ZeroMemory(g->table1, sizeof(g->table1));
    ZeroMemory(g->table2, sizeof(g->table2));
    ZeroMemory(g->table3, sizeof(g->table3));
    ZeroMemory(g->table4, sizeof(g->table4));
    ZeroMemory(g->table5, sizeof(g->table5));

    // ---- list 1 (table1) ----
    BYTE* p = g->list1;
    int type = (int)*p;
    g->table1[type] = p;
    p += (p[1] & 0x1f) * 4;
    if (type != 0) {
        do {
            LogAppend("%4.4s:[1] type%02X Unknown. Doesnt work\r\n", (char*)g->chunk, type);
            type = (int)*p;
            g->table1[type] = p;
            p += (p[1] & 0x1f) * 4;
        } while (type != 0);
    }

    // ---- list 2 (table2 + elements + animation channels) ----
    p = g->list2;
    type = (int)*p;
    g->table2[type] = p;
    while (type != 0) {
        if (type == 1) {
            BYTE* rec = p;
            int kind = (int)rec[0x21];
            DATHEAD* sub = NULL;
            if (kind == 0x0b) {
                sub = FindChunkFallback(g->file, *(DWORD*)(rec + 0x0c), 0x1f, NULL);
                if (sub) {
                    EffectElementA* el = new EffectElementA();
                    g->element = el;
                    el->Setup((BYTE*)sub);
                }
            } else if (kind == 0x0e) {
                sub = FindChunkFallback(g->file, *(DWORD*)(rec + 0x0c), 0x21, NULL);
                if (sub) {
                    EffectElementB* el = new EffectElementB();
                    g->element = el;
                    el->Setup((BYTE*)sub);
                }
            } else if (kind == 0x1d) {
                sub = FindChunkFallback(g->file, *(DWORD*)(rec + 0x0c), 0x25, NULL);
                if (sub) {
                    EffectElementC* el = new EffectElementC();
                    g->element = el;
                    el->Setup((BYTE*)sub);
                }
            }
            // kind 0x3d: sound-group entry (e.g. 2944 ファイア gs00); the
            // referenced type-0x3d chunk is played by CreateEffectGroup().
            if (!g->element && kind != 0x3d) {
                DebugPrintf("not found ID:%4.4s %02X %02X :: %d %d %d",
                    (char*)(rec + 0x0c), rec[0x20], rec[0x21],
                    *(short*)(rec + 4), *(short*)(rec + 6), *(short*)(rec + 8));
                LogAppend("%4.4s: not found ID:%4.4s %02X %02X :: %d %d %d\r\n",
                    (char*)g->chunk, (char*)(rec + 0x0c), rec[0x20], rec[0x21],
                    *(short*)(rec + 4), *(short*)(rec + 6), *(short*)(rec + 8));
            } else if (g->element) {
                DebugPrintf("    found ID:%4.4s %02X %02X :: %d %d %d",
                    (char*)(rec + 0x0c), rec[0x20], rec[0x21],
                    *(short*)(rec + 4), *(short*)(rec + 6), *(short*)(rec + 8));
            }
            g->particleLife = (int)*(WORD*)(rec + 0x22);
        } else if ((type >= 0x21 && type <= 0x2f) || (type >= 0x33 && type <= 0x36) || type == 0x39) {
            DATHEAD* sub = FindChunkFallback(g->file, *(DWORD*)(p + 8), 0x19, NULL);
            if (sub) g->table5[type] = (BYTE*)sub + 0x10;
        }

        // allowed types check (second switch in 0x4041B0)
        BOOL allowed =
            (type == 1 || type == 2 || type == 3 || type == 6 || type == 7 || type == 8 ||
             type == 9 || type == 10 || type == 0x0b || type == 0x0c || type == 0x0f ||
             (type >= 0x10 && type <= 0x13) || type == 0x16 || type == 0x1e || type == 0x1f ||
             (type >= 0x21 && type <= 0x2f) || type == 0x41);
        if (!allowed) {
            LogAppend("%4.4s:[2] type%02X Unknown. Doesnt work\r\n", (char*)g->chunk, type);
        }

        p += (p[1] & 0x1f) * 4;
        type = (int)*p;
        g->table2[type] = p;
    }

    // ---- list 3 (table3) ----
    p = g->list3;
    type = (int)*p;
    g->table3[type] = p;
    p += (p[1] & 0x1f) * 4;
    while (type != 0) {
        BOOL allowed =
            (type == 2 || type == 5 || type == 8 ||
             (type >= 0x0f && type <= 0x1d) || type == 0x27 || type == 0x28);
        if (!allowed) {
            LogAppend("%4.4s:[3] type%02X Unknown. Doesnt work\r\n", (char*)g->chunk, type);
        }
        type = (int)*p;
        g->table3[type] = p;
        p += (p[1] & 0x1f) * 4;
    }

    // ---- list 4 (table4): all types reported unknown by original ----
    p = g->list4;
    type = (int)*p;
    g->table4[type] = p;
    p += (p[1] & 0x1f) * 4;
    while (type != 0) {
        LogAppend("%4.4s:[4] type%02X Unknown. Doesnt work\r\n", (char*)g->chunk, type);
        type = (int)*p;
        g->table4[type] = p;
        p += (p[1] & 0x1f) * 4;
    }
    return TRUE;
}

// 0x4046D0
static BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id)
{
    if (!file->pdat || file->dwSize == 0) return FALSE;
    DWORD flags = *(DWORD*)(file->pdat + 4);
    if (((flags & 0x7f) != 1) || (((flags >> 7) & 0x7ffff) == 0) ||
        (((flags >> 7) & 0x7ffff) * 16 > file->dwSize)) return FALSE;
    FFXIFile* used = NULL;
    DATHEAD* chunk = FindChunkFallback(file, (DWORD)id, 5, &used);
    if (!chunk) return FALSE;
    g->file = used ? used : file;
    return ParseEffectGroupChunk(g, (BYTE*)chunk);
}

// 0x4055A0: timeline command 2 -- create effect group (type-5 chunk)
static void CreateEffectGroup(Effect* e, int duration, int id)
{
    EffectGroup* g = new EffectGroup();
    ZeroMemory(g, sizeof(EffectGroup));
    g->duration = duration;
    e->groups[e->groupCount++] = g;
    LoadEffectGroup(g, e->file, id);

    // Groups can also carry a sound via a list2 type-1 record with kind 0x3d
    // (e.g. 2944 ファイア gs00, 2821 ホーリー g0s0).
    if (g->chunk && g->list2 && *g->list2 != '\0') {
        BYTE* p = g->list2;
        int type = (int)*p;
        while (type != 0) {
            if (type == 1 && p[0x21] == 0x3d) {
                SpawnSoundElement(e, (int)*(WORD*)(p + 0x22), *(DWORD*)(p + 0x0c));
            }
            int step = (p[1] & 0x1f) * 4;
            if (step <= 0) break;
            p += step;
            type = (int)*p;
        }
    }
}

// 0x403880
static BOOL UpdateParticle(EffectGroup* g, Particle* p)
{
    if (p->age < g->particleLife) {
        if (g->table3[2]) {
            p->pos[0] += p->dpos[0];
            p->pos[1] += p->dpos[1];
            p->pos[2] += p->dpos[2];
        }
        if (g->table3[5]) {
            p->rot[0] += p->drot[0];
            p->rot[1] += p->drot[1];
            p->rot[2] += p->drot[2];
        }
        if (g->table3[8]) {
            p->scale[0] += p->dscale[0];
            p->scale[1] += p->dscale[1];
            p->scale[2] += p->dscale[2];
        }
        if (g->table3[0x27]) p->uv[0] += p->duv[0];
        if (g->table3[0x28]) p->uv[1] += p->duv[1];
        p->age++;
    }
    return TRUE;
}

// 0x404750: particle emitter / updater
static BOOL UpdateParticleSystem(EffectGroup* g)
{
    if (!g->chunk || !g->list2 || *g->list2 == '\0') return FALSE;

    if (g->curFrame < g->duration) {
        if (g->curFrame % ((int)*(WORD*)(g->chunk + 0x76) + 1) == 0) {
            int maxSpawn = (int)*(BYTE*)(g->chunk + 0x78);
            for (int n = 0; n <= maxSpawn; n++) {
                Particle* p = new Particle();
                ZeroMemory(p, sizeof(Particle));

                float basePos[3] = { 0.0f, 0.0f, 0.0f };
                BYTE* r = NULL;

                if ((r = g->table2[1]) != NULL) {
                    basePos[0] = *(float*)(r + 0x14);
                    basePos[1] = *(float*)(r + 0x18);
                    basePos[2] = *(float*)(r + 0x1c);
                    p->pos[0] = basePos[0];
                    p->pos[1] = basePos[1];
                    p->pos[2] = basePos[2];
                }
                if ((r = g->table2[2]) != NULL) {
                    p->dpos[0] += *(float*)(r + 4);
                    p->dpos[1] += *(float*)(r + 8);
                    p->dpos[2] += *(float*)(r + 0x0c);
                }
                if ((r = g->table2[3]) != NULL) {
                    p->dpos[0] += Rand01() * *(float*)(r + 4);
                    p->dpos[1] += Rand01() * *(float*)(r + 8);
                    p->dpos[2] += Rand01() * *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x0b]) != NULL) {
                    p->drot[0] += *(float*)(r + 4);
                    p->drot[1] += *(float*)(r + 8);
                    p->drot[2] += *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x0c]) != NULL) {
                    p->drot[0] += Rand01() * *(float*)(r + 4);
                    p->drot[1] += Rand01() * *(float*)(r + 8);
                    p->drot[2] += Rand01() * *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x12]) != NULL) {
                    p->dscale[0] += *(float*)(r + 4);
                    p->dscale[1] += *(float*)(r + 8);
                    p->dscale[2] += *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x13]) != NULL) {
                    p->dscale[0] += Rand01() * *(float*)(r + 4);
                    p->dscale[1] += Rand01() * *(float*)(r + 8);
                    p->dscale[2] += Rand01() * *(float*)(r + 0x0c);
                }
                if ((r = g->table2[6]) != NULL) {
                    // random sphere position offset: radius range [rec+8, rec+8+rec+4]
                    // rotated by a random yaw/pitch/roll
                    float radius = *(float*)(r + 8) + Rand01() * *(float*)(r + 4);
                    float roll   = Rand01() * 6.283185f;
                    float pitch  = Rand01() * 6.283185f;
                    float yaw    = Rand01() * 6.283185f;
                    D3DXMATRIX rm;
                    D3DXVECTOR3 v;
                    D3DXMatrixRotationYawPitchRoll(&rm, yaw, pitch, roll);
                    D3DXVECTOR3 unit(radius, 0.0f, 0.0f);
                    D3DXVec3TransformCoord(&v, &unit, &rm);
                    p->pos[0] += v.x;
                    p->pos[1] += v.y;
                    p->pos[2] += v.z;
                }

                float speed = 0.0f;
                if ((r = g->table2[0x08]) != NULL) speed = *(float*)(r + 4);
                if ((r = g->table2[0x41]) != NULL) speed += Rand01() * *(float*)(r + 4);

                if ((r = g->table2[0x07]) != NULL) {
                    // random direction: unit X rotated by random yaw/pitch/roll,
                    // scaled per axis, normalized
                    float roll   = Rand01() * 6.283185f;
                    float pitch  = Rand01() * 6.283185f;
                    float yaw    = Rand01() * 6.283185f;
                    D3DXMATRIX rm;
                    D3DXVECTOR3 dir;
                    D3DXMatrixRotationYawPitchRoll(&rm, yaw, pitch, roll);
                    D3DXVECTOR3 unit(1.0f, 0.0f, 0.0f);
                    D3DXVec3TransformCoord(&dir, &unit, &rm);
                    dir.x *= *(float*)(r + 0x0c);
                    dir.y *= *(float*)(r + 0x10);
                    dir.z *= *(float*)(r + 0x14);
                    D3DXVec3Normalize(&dir, &dir);
                    float dist = (float)(g->particleLife + 1) * speed;
                    p->pos[0] += dir.x * dist;
                    p->pos[1] += dir.y * dist;
                    p->pos[2] += dir.z * dist;
                    p->dpos[0] -= dir.x * speed;
                    p->dpos[1] -= dir.y * speed;
                    p->dpos[2] -= dir.z * speed;
                }

                if ((r = g->table2[0x09]) != NULL) {
                    p->rot[0] = *(float*)(r + 4);
                    p->rot[1] = *(float*)(r + 8);
                    p->rot[2] = *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x0a]) != NULL) {
                    p->rot[0] += Rand01() * *(float*)(r + 4);
                    p->rot[1] += Rand01() * *(float*)(r + 8);
                    p->rot[2] += Rand01() * *(float*)(r + 0x0c);
                }

                p->scale[0] = p->scale[1] = p->scale[2] = 1.0f;
                if ((r = g->table2[0x0f]) != NULL) {
                    p->scale[0] = *(float*)(r + 4);
                    p->scale[1] = *(float*)(r + 8);
                    p->scale[2] = *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x10]) != NULL) {
                    p->scale[0] += Rand01() * *(float*)(r + 4);
                    p->scale[1] += Rand01() * *(float*)(r + 8);
                    p->scale[2] += Rand01() * *(float*)(r + 0x0c);
                }
                if ((r = g->table2[0x11]) != NULL) {
                    float rv = Rand01() * *(float*)(r + 4);
                    p->scale[0] += rv;
                    p->scale[1] += rv;
                    p->scale[2] += rv;
                }

                if ((r = g->table2[0x1f]) != NULL) {
                    float f1  = *(float*)(r + 4);
                    float f2  = *(float*)(r + 8);
                    float f6  = *(float*)(r + 0x0c);
                    int   div = *(int*)(r + 0x2c);
                    float f2b = *(float*)(r + 0x14);
                    float f3  = *(float*)(r + 0x20);
                    float f4  = *(float*)(r + 0x24);
                    float rad = Rand01() * f1 + f2;
                    float ang = ((float)g->spawnCounter * 6.283185f) / (float)(div + 1);
                    float rnd = Rand01() * f4;
                    p->pos[0] += (float)cos(ang) * f6 * rad;
                    p->pos[1] += rnd + f3;
                    p->pos[2] += (float)sin(ang) * f2b * rad;
                }

                if (!g->table2[0x07] && (g->table2[0x08] || g->table2[0x41])) {
                    // move along direction from base position at constant speed
                    float dx = p->pos[0] - basePos[0];
                    float dy = p->pos[1] - basePos[1];
                    float dz = p->pos[2] - basePos[2];
                    float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 > 0.0f) {
                        float inv = 1.0f / d2;
                        float ux = (float)sqrt(dx * dx * inv); if (dx < 0.0f) ux = -ux;
                        float uy = (float)sqrt(dy * dy * inv); if (dy < 0.0f) uy = -uy;
                        float uz = (float)sqrt(dz * dz * inv); if (dz < 0.0f) uz = -uz;
                        p->dpos[0] += ux * speed;
                        p->dpos[1] += uy * speed;
                        p->dpos[2] += uz * speed;
                    }
                }

                if ((r = g->table3[0x27]) != NULL) p->duv[0] = *(float*)(r + 4);
                if ((r = g->table3[0x28]) != NULL) p->duv[1] = *(float*)(r + 4);

                p->age = 0;
                g->particles[g->particleCount] = p;
                g->particleCount++;
                g->spawnCounter++;
            }
        }
        g->curFrame++;
    }

    for (int i = 0; i < g->particleCount; i++)
        UpdateParticle(g, g->particles[i]);

    int i = 0;
    while (i < g->particleCount) {
        if (g->particles[i]->age < g->particleLife) {
            i++;
        } else {
            delete g->particles[i];
            memmove(&g->particles[i], &g->particles[i + 1],
                    (g->particleCount - i - 1) * sizeof(Particle*));
            g->particleCount--;
        }
    }
    return TRUE;
}

// 0x4050B0: draw a particle sprite (keyframed channels + world matrix)
static BOOL DrawParticleSprite(EffectGroup* g, Particle* p)
{
    if (!g->chunk) return FALSE;
    if (p->age < g->particleLife) {
        float t = (float)p->age / (float)(g->particleLife + 1);

        float pos[3]   = { p->pos[0], p->pos[1], p->pos[2] };
        float rot[3]   = { p->rot[0], p->rot[1], p->rot[2] };
        float scale[3] = { p->scale[0], p->scale[1], p->scale[2] };

        if (g->table2[0x1e]) {
            DWORD mask = *(DWORD*)(g->table2[0x1e] + 4);
            g_pD3DDevice->SetRenderState(D3DRS_BLENDOP,
                (mask & 2) ? D3DBLENDOP_REVSUBTRACT : D3DBLENDOP_ADD);
            g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND,
                (mask & 4) ? D3DBLEND_INVSRCALPHA : D3DBLEND_ONE);
        }

        if (g->table2[0x21] && g->table5[0x21]) pos[0] = InterpKeyframe((float*)g->table5[0x21], t);
        if (g->table2[0x22] && g->table5[0x22]) pos[1] = InterpKeyframe((float*)g->table5[0x22], t);
        if (g->table2[0x23] && g->table5[0x23]) pos[2] = InterpKeyframe((float*)g->table5[0x23], t);

        if (g->table2[0x24] && g->table5[0x24]) rot[0] = InterpKeyframe((float*)g->table5[0x24], t);
        if (g->table2[0x25] && g->table5[0x25]) rot[1] = InterpKeyframe((float*)g->table5[0x25], t);
        if (g->table2[0x26] && g->table5[0x26]) rot[2] = InterpKeyframe((float*)g->table5[0x26], t);

        if (g->table2[0x27] && g->table5[0x27]) scale[0] = InterpKeyframe((float*)g->table5[0x27], t);
        if (g->table2[0x28] && g->table5[0x28]) scale[1] = InterpKeyframe((float*)g->table5[0x28], t);
        if (g->table2[0x29] && g->table5[0x29]) scale[2] = InterpKeyframe((float*)g->table5[0x29], t);

        if (g->table2[0x16] && g->element) {
            DWORD c = *(DWORD*)(g->table2[0x16] + 4);
            g->element->SwapRedBlue(c);
            g->element->SetAlpha((float)((c >> 24) & 0xff) / 255.0f);
        }
        if (g->table2[0x2a] && g->table5[0x2a] && g->element)
            g->element->SetBlue(InterpKeyframe((float*)g->table5[0x2a], t));
        if (g->table2[0x2b] && g->table5[0x2b] && g->element)
            g->element->SetGreen(InterpKeyframe((float*)g->table5[0x2b], t));
        if (g->table2[0x2c] && g->table5[0x2c] && g->element)
            g->element->SetRed(InterpKeyframe((float*)g->table5[0x2c], t));
        if (g->table2[0x2d] && g->table5[0x2d] && g->element)
            g->element->SetAlpha(InterpKeyframe((float*)g->table5[0x2d], t));

        float uv[2] = { p->uv[0], p->uv[1] };
        if (g->table2[0x2e] && g->table5[0x2e]) uv[0] = InterpKeyframe((float*)g->table5[0x2e], t);
        if (g->table2[0x2f] && g->table5[0x2f]) uv[1] = InterpKeyframe((float*)g->table5[0x2f], t);
        if (g->element) {
            g->element->m_uvU = uv[0];
            g->element->m_uvV = uv[1];
        }

        D3DXMATRIX matWorld, matTmp;
        D3DXMatrixIdentity(&matWorld);
        D3DXMatrixScaling(&matTmp, scale[0], scale[1], scale[2]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);
        D3DXMatrixRotationY(&matTmp, rot[1]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);
        D3DXMatrixRotationX(&matTmp, rot[0]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);
        D3DXMatrixRotationZ(&matTmp, rot[2]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);
        D3DXMatrixTranslation(&matTmp, pos[0], pos[1], pos[2]);
        D3DXMatrixMultiply(&matWorld, &matWorld, &matTmp);

        g_pD3DDevice->SetTransform(D3DTS_WORLD, &matWorld);
        if (g->element) g->element->Draw(t);
    }
    return TRUE;
}

// 0x405610: set render states and draw all particles of a group
static BOOL DrawEffectGroup(EffectGroup* g)
{
    if (!g->chunk) return FALSE;

    g_pD3DDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    g_pD3DDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    g_pD3DDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE4X);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE4X);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    g_pD3DDevice->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    g_pD3DDevice->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);

    for (int i = 0; i < g->particleCount; i++) {
        g_pD3DDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        g_pD3DDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        g_pD3DDevice->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        g_pD3DDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
        DrawParticleSprite(g, g->particles[i]);
    }
    return TRUE;
}

// 0x4057A0: timeline processing + group/sub-effect/sound updates
static BOOL UpdateEffectFrame(Effect* e)
{
    if (!e->mainChunk) return FALSE;

    BYTE* rec = e->timeline;
    if (rec && *rec != '\0') {
        short delta = *(short*)(rec + 4);
        short arg   = *(short*)(rec + 6);
        if (e->eventTime <= e->frame) {
            do {
                if (*rec == 0) break;
                if (*rec == 2) {
                    CreateEffectGroup(e, (int)arg, *(int*)(rec + 8));
                } else if (*rec == 3) {
                    SpawnSubEffect(e, (int)arg, *(int*)(rec + 8));
                } else if (*rec == 0x0a || *rec == 0x0b || *rec == 0x4a || *rec == 0x53 || *rec == 0x60) {
                    // Sound events with identical 0x20-byte record layout:
                    // 0x0b in original data; 0x0a/0x4a/0x53/0x60 in newer FFXI data
                    // (e.g. 3066 エスケプ, 4992 デジョン, 2914 バイグニス, 3310 レベルアップ, 3115 バリスタ)
                    SpawnSoundElement(e, (int)arg, *(int*)(rec + 8));
                }
                rec += (signed char)rec[1] * 4;
                e->timeline = rec;
                e->eventTime += (int)delta;
                delta = *(short*)(rec + 4);
                arg   = *(short*)(rec + 6);
            } while (e->eventTime <= e->frame && *rec != 0);
        }
        e->frame++;
    }

    for (int i = 0; i < e->groupCount; i++)
        UpdateParticleSystem(e->groups[i]);

    for (int i = 0; i < e->subCount; i++)
        UpdateEffectFrame(e->subEffects[i]);

    for (int i = 0; i < e->soundCount; i++) {
        SoundElement* s = e->sounds[i];
        if (s && s->chunk && s->curTime < s->maxTime)
            s->curTime++;
    }
    return TRUE;
}

// 0x4058F0: draw groups, sub-effects, start sounds
static BOOL DrawEffectFrame(Effect* e)
{
    for (int i = 0; i < e->groupCount; i++)
        DrawEffectGroup(e->groups[i]);

    for (int i = 0; i < e->subCount; i++)
        DrawEffectFrame(e->subEffects[i]);

    for (int i = 0; i < e->soundCount; i++) {
        SoundElement* s = e->sounds[i];
        if (s && s->chunk && s->started == 0 && s->wave != NULL) {
            s->wave->Play();
            s->started = 1;
        }
    }
    return TRUE;
}

// 0x405AB0: render one frame (HUD text + effect)
static void RenderFrame(void)
{
    if (!g_bD3DReady) return;

    RECT rc;
    GetClientRect(g_hwndMain, &rc);
    rc.top += (rc.bottom - rc.top) / 3;
    RECT hud = { 0, 0, 320, 480 };

    BOOL haveEffect = (g_effectFile.pdat != NULL &&
                       g_effectFile.dwSize != 0 &&
                       g_pEffect != NULL);

    if (!haveEffect) {
        g_pD3DDevice->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0);
        g_pD3DDevice->BeginScene();
        if (g_pFont) {
            char msg[256];
            lstrcpyA(msg, "この番号のエフェクトはありません。");
            g_pFont->DrawTextA(NULL, msg, -1, &rc, DT_CENTER, 0xFFFFFFFF);
        }
        g_pD3DDevice->EndScene();
        g_pD3DDevice->Present(NULL, NULL, NULL, NULL);
        return;
    }

    D3DXVECTOR3 eye(0.0f, 0.05f, -5.0f);
    D3DXVECTOR3 at(0.0f, 0.0f, 0.0f);
    D3DXVECTOR3 up(0.0f, -1.0f, 0.0f);
    D3DXMATRIX matView, matProj, matWorld;
    D3DXMatrixLookAtLH(&matView, &eye, &at, &up);
    g_pD3DDevice->SetTransform(D3DTS_VIEW, &matView);

    D3DXMatrixPerspectiveFovLH(&matProj, 0.7853981f, 1.3333334f, 1.0f, 20.0f);
    g_pD3DDevice->SetTransform(D3DTS_PROJECTION, &matProj);

    D3DXMatrixIdentity(&matWorld);
    g_pD3DDevice->SetTransform(D3DTS_WORLD, &matWorld);

    g_pD3DDevice->LightEnable(0, FALSE);
    g_pD3DDevice->SetRenderState((D3DRENDERSTATETYPE)0x89, 0); // D3DRS_LIGHTING
    g_pD3DDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    g_pD3DDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
    g_pD3DDevice->SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD);
    g_pD3DDevice->SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, TRUE);

    g_pD3DDevice->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff2a172d, 1.0f, 0);
    g_pD3DDevice->BeginScene();
    DrawEffectFrame(g_pEffect);
    if (g_pFont) {
        g_pFont->DrawTextA(NULL, g_debugLog, -1, &hud, 0, 0xFFFFFF00);
    }
    g_pD3DDevice->EndScene();
    g_pD3DDevice->Present(NULL, NULL, NULL, NULL);
}

// =============================================================================
// Effect panel (independent palette window)
// =============================================================================
static int LoadEffect(void);

static void PositionEffectPanel(void)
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

static void PopulatePanelList(int categoryIndex)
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

static void ApplyPanelEffect(int effectNo)
{
    // Always reload: a different row may share the same effect number
    // (e.g. 2967 サンダーIV / サンダーV) and its name must update the title.
    g_effectNo = effectNo;
    LoadEffect();
}

// Name of the entry currently selected in the panel list, if its number
// matches effectNo. Lets duplicate numbers (e.g. 2967) show the name of the
// chosen row in the main window title.
static const char* PanelSelectedNameForEffect(int effectNo)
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

static void SyncPanelToCurrentEffect(void)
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
static int ReadPanelIniInt(const char* key, int defaultValue)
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

static void SavePanelState(void)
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

static void ToggleEffectPanel(void)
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

static LRESULT CALLBACK PanelWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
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

static void CreateEffectPanel(HINSTANCE hInstance, bool visible)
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

static void CreateMainMenu(void)
{
    g_hMenuMain = CreateMenu();
    HMENU hView = CreatePopupMenu();
    AppendMenuA(hView, MF_STRING, IDM_TOGGLE_PANEL, "エフェクトパネル(&P)");
    AppendMenuA(hView, MF_SEPARATOR, 0, NULL);
    AppendMenuA(hView, MF_STRING, IDM_EXIT, "終了(&X)");
    AppendMenuA(g_hMenuMain, MF_POPUP, (UINT_PTR)hView, "表示(&V)");
    SetMenu(g_hwndMain, g_hMenuMain);
}

// =============================================================================
// Effect loading / window procedure / WinMain
// =============================================================================

// 0x405E30: load effect number g_effectNo, update window title
static int LoadEffect(void)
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

    bool loaded = g_effectFile.Load((DWORD)g_effectNo);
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
                g_effectTitleName[0] = '\0';
                const char* panelName = PanelSelectedNameForEffect(g_effectNo);
                if (panelName && panelName[0] != '\0') {
                    lstrcpynA(g_effectTitleName, panelName, sizeof(g_effectTitleName));
                } else {
                    for (int i = 0; i < g_effectNameCount; i++) {
                        if (g_effectNames[i].no == g_effectNo) {
                            lstrcpynA(g_effectTitleName, g_effectNames[i].name, sizeof(g_effectTitleName));
                            break;
                        }
                    }
                }
                if (g_effectTitleName[0] == '\0') {
                    // original fallback: first DWORD of the loaded file data
                    memcpy(g_effectTitleName, g_effectFile.pdat, 4);
                    g_effectTitleName[4] = '\0';
                }
                char title[512];
                int dirLen = lstrlenA(g_ffxiDir);
                wsprintfA(title, "FFXITool5 %s [%d] %s %s",
                          g_effectTitleName, g_effectNo,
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
            wsprintfA(title, "FFXITool5 [%d] %s %s",
                      g_effectNo, g_effectFile.filename + dirLen, FFXITOOL_VERSION);
            SetWindowTextA(g_hwndMain, title);
            SyncPanelToCurrentEffect();
            return 0;
        }
    }

    char title[512];
    wsprintfA(title, "FFXITool5 [%d] %s %s", g_effectNo, "", FFXITOOL_VERSION);
    SetWindowTextA(g_hwndMain, title);
    SyncPanelToCurrentEffect();
    return 0;
}

// 0x406120: window procedure (created manually during Ghidra analysis)
LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg) {
    case WM_KEYDOWN:
        if (wParam == 'k') {
            for (int i = 0; i < 1001; i++) {
                g_effectNo++;
                if (LoadEffect()) return 0;
            }
            return 0;
        }
        if (wParam == 'm') {
            for (int i = 0; i < 1001; i++) {
                g_effectNo--;
                if (LoadEffect()) return 0;
            }
            return 0;
        }
        if (wParam == VK_SPACE) {
            LoadEffect();
            return 0;
        }
        switch (wParam) {
        case '1': g_effectNo = 0xAF1;  LoadEffect(); return 0;
        case '2': g_effectNo = 0xB80;  LoadEffect(); return 0;
        case '3': g_effectNo = 0xC33;  LoadEffect(); return 0;
        case '4': g_effectNo = 0xC60;  LoadEffect(); return 0;
        case '5': g_effectNo = 0xCC3;  LoadEffect(); return 0;
        case '6': g_effectNo = 0x113C; LoadEffect(); return 0;
        case '7': g_effectNo = 0x1330; LoadEffect(); return 0;
        case '8': g_effectNo = 0xD4E;  LoadEffect(); return 0;
        case '9': g_effectNo = 0xC44C; LoadEffect(); return 0;
        case '0': g_effectNo = 0xD66;  LoadEffect(); return 0;
        case 'Q': g_effectNo = 0xBF8;  LoadEffect(); return 0;
        case 'W': g_effectNo = 0xCED;  LoadEffect(); return 0;
        case 'E': g_effectNo = 0x13AE; LoadEffect(); return 0;
        case 'R': g_effectNo = 0x13F8; LoadEffect(); return 0;
        default: return 0;
        }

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

// 0x406350: WinMain
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    (void)hPrevInstance;
    (void)lpCmdLine;

    InitFFXIDataFolder();
    // Shared common effect chunks (ROM\0\0.DAT): fallback for mdam / hit* / etc.
    g_sharedReady = g_sharedFile.Load(0);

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

    // ---- parse effect.txt (*EFFECT INFO section: "id,name") ----
    // File is UTF-8; names are converted to ANSI (CP932) for the ANSI APIs.
    // A legacy CP932 file is also accepted as a fallback.
    FILE* fp = fopen(".\\effect.txt", "r");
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
                long no = atol(p);
                char* comma = strchr(p, ',');
                if (comma) {
                    char* name = comma + 1;
                    for (char* q = name; *q; q++) {
                        if (*q == '\r' || *q == '\n') *q = '\0';
                    }
                    if (no > 0 && g_effectNameCount < (int)(sizeof(g_effectNames) / sizeof(g_effectNames[0]))) {
                        g_effectNames[g_effectNameCount].no = (int)no;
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
        }
        fclose(fp);
    }

    // ---- restore panel state from .\ffxitool.ini ----
    int iniVisible = ReadPanelIniInt("PANEL", 1);
    int iniCat = ReadPanelIniInt("PANEL_CATEGORY", -1);
    int iniEffect = ReadPanelIniInt("PANEL_EFFECT", 0);
    if (iniEffect > 0) {
        for (int i = 0; i < g_effectNameCount; i++) {
            if (g_effectNames[i].no == iniEffect && g_effectNames[i].category >= 0) {
                g_effectNo = iniEffect;
                break;
            }
        }
    }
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


