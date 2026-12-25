#pragma once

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
// Constants
// -----------------------------------------------------------------------------
#define PALLADIUM_VERSION "Ver.0.1"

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

// Simple 24-byte vertex used by effect element rendering
struct SimpleVertex
{
    float x, y, z;
    DWORD color;
    float u, v;
};

// -----------------------------------------------------------------------------
// Texture cache
// -----------------------------------------------------------------------------
struct TexCacheEntry
{
    char id[16];
    BYTE used;
    IDirect3DTexture9* pTex;
};

#define MAX_TEXTURES 4096

// -----------------------------------------------------------------------------
// FFXIFile
// -----------------------------------------------------------------------------
struct FFXIFile
{
    BYTE* pData;                // +0x00 iteration cursor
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

    bool LoadFile();
    bool LoadDirect(const char* relPath);
    DATHEAD* FindChunk(DWORD id, int type);
};

// -----------------------------------------------------------------------------
// Effect / particle data structures
// -----------------------------------------------------------------------------
struct Effect;
struct EffectGroup;
struct SoundElement;
class  EffectElement;
class  WaveBuffer;

struct Particle
{
    int   age;          // [0] age counter
    float pos[3];       // [1..3] position
    float rot[3];       // [4..6] rotation (X,Y,Z)
    float scale[3];     // [7..9] scale (default 1.0)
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

struct EffectGroup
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

struct Effect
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

// Effect names loaded from effect_renew.txt
struct EffectNameEntry
{
    char path[256];  // relative DAT path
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

// Effect panel control IDs / limits
#define IDM_TOGGLE_PANEL 1001
#define IDM_EXIT 1002
#define IDC_PANEL_CATEGORY 2001
#define IDC_PANEL_LIST 2002
#define IDC_PANEL_SCHEDULE 2003
#define MAX_SCHEDULES 64

// -----------------------------------------------------------------------------
// Channel effect engine helpers (record / particle layout)
// -----------------------------------------------------------------------------
union ChanWord { DWORD u; float f; const void* p; };

#define PARTICLE_BASE_BYTES 0x108
#define P_DW_MATRIX   0x10
#define P_DW_POS      0x20
#define P_DW_ROT      0x23
#define P_DW_SCALE    0x26
#define P_DW_COLOR    0x29
#define P_DW_UV       0x2D
#define P_DW_TEXCOLOR 0x33
#define P_DW_TEXPARAM 0x37
#define P_DW_AGE      0x3B
#define P_DW_RATIO    0x3C
#define P_DW_GROUP    0x40
#define P_DW_GROUPID  0x41

inline int RecType(const BYTE* rec) { return rec[0]; }
inline int RecLen(const BYTE* rec)  { return (rec[1] & 0x1f) * 4; }
inline int RecChannel(const BYTE* rec) { return (int)(*(const DWORD*)rec >> 13); }
inline ChanWord* ParticleExt(BYTE* particle, int ch) { return ((ChanWord*)particle) + 0x42 + ch; }

// -----------------------------------------------------------------------------
// Shared globals (definitions live in their owning .cpp)
// -----------------------------------------------------------------------------
extern char g_ffxiDir[512];
extern LPDIRECT3D9         g_pD3D;
extern LPDIRECT3DDEVICE9   g_pD3DDevice;
extern BOOL                g_bSetupOK;
extern HWND                g_hwndMain;
extern BOOL                g_bD3DReady;
extern ID3DXFont*          g_pFont;
extern D3DCAPS9            g_d3dCaps;

extern LPDIRECTSOUND8      g_pDSD;
extern LPDIRECTSOUNDBUFFER g_pDSP;
extern BOOL                g_bDSOK;

extern int                 g_effectIndex;
extern char                g_debugLog[4096];

extern TexCacheEntry       g_texCache[MAX_TEXTURES];
extern int                 g_texCount;

extern FFXIFile            g_effectFile;
extern FFXIFile            g_sharedFile;
extern bool                g_sharedReady;
extern Effect*             g_pEffect;

extern EffectCategory      g_categories[MAX_EFFECT_CATEGORIES];
extern int                 g_categoryCount;
extern EffectNameEntry     g_effectNames[4096];
extern int                 g_effectNameCount;
extern char                g_effectTitleName[68];

extern char                g_schedules[MAX_SCHEDULES][5];
extern int                 g_scheduleCount;
extern char                g_selectedSchedule[5];

extern HWND                g_hwndPanel;
extern HWND                g_hwndSchedule;
extern HFONT               g_hFontPanel;
extern bool                g_panelUpdating;

// -----------------------------------------------------------------------------
// Function prototypes
// -----------------------------------------------------------------------------
// util
bool Utf8ToAnsi(const char* src, char* dst, int cbDst);
float Rand01();
void DebugPrintf(LPCSTR fmt, ...);
void LogAppend(const char* fmt, ...);
DWORD MulColorARGB(DWORD a, DWORD b);
float InterpKeyframe(const float* key, float t);

// ffxi_file
void InitFFXIDataFolder(void);
void InitSharedFile(void);
DATHEAD* FindChunkFallback(FFXIFile* primary, DWORD id, int type, FFXIFile** usedFile);

// d3d_gfx
IDirect3DTexture9* CreatTex(LPSTR dat);
BOOL InitD3D(HWND hwnd);
void CleanUpD3D(void);
IDirect3DTexture9* FindCachedTexture(const void* id16);
BOOL RegisterTextureChunk(BYTE* payload);
void RenderFrame(void);

// sound
BOOL InitSoundDS(HWND hwnd);
void CleanUpDS(void);
BOOL LoadSe(DWORD no, LPSTR filename);
WaveBuffer* ImgLoad(LPCSTR fname);
BOOL InitSoundElement(SoundElement* s, BYTE* chunk);
BOOL ParseSoundElement(SoundElement* s, FFXIFile* file, int id);
void SpawnSoundElement(Effect* e, int maxTime, int id);

// effect_data
BOOL FreeGroupData(EffectGroup* g);
BOOL FreeEffect(Effect* e);
BOOL SetupMainChunk(Effect* e, BYTE* chunk);
BOOL FindMainChunk(Effect* e, FFXIFile* file, DWORD id);
void SpawnSubEffect(Effect* e, int param, int id);
void EnumerateSchedules(FFXIFile* file);
void ChooseDefaultSchedule(void);
void RefreshScheduleCombo(void);
BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id);
BOOL ParseEffectGroupChunk(EffectGroup* g, BYTE* chunk);
void CreateEffectGroup(Effect* e, int duration, int id);

// effect_runtime
BOOL UpdateParticle(EffectGroup* g, Particle* p);
BOOL UpdateParticleSystem(EffectGroup* g);
BOOL DrawParticleSprite(EffectGroup* g, Particle* p);
BOOL DrawEffectGroup(EffectGroup* g);
BOOL UpdateEffectFrame(Effect* e);
BOOL DrawEffectFrame(Effect* e);

// panel
void PositionEffectPanel(void);
void PopulatePanelList(int categoryIndex);
void ApplyPanelEffect(int effectIndex);
const char* PanelSelectedNameForEffect(int effectIndex);
void SyncPanelToCurrentEffect(void);
void ToggleEffectPanel(void);
void CreateEffectPanel(HINSTANCE hInstance);
void CreateMainMenu(void);
LRESULT CALLBACK PanelWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

// main
int LoadEffect(void);
