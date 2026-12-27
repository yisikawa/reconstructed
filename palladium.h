#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <xaudio2.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include "dx11_math.h"

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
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

// Simple 24-byte vertex used by effect element rendering
struct SimpleVertex
{
    float x, y, z;
    DWORD color;
    float u, v;
};

// -----------------------------------------------------------------------------
// DX11 renderer types
// -----------------------------------------------------------------------------
typedef ID3D11ShaderResourceView GfxTexture;

enum GfxVertexLayout
{
    GFX_LAYOUT_TEXVERTEX = 0,
    GFX_LAYOUT_SIMPLE    = 1,
    GFX_LAYOUT_COLOR     = 2
};

// -----------------------------------------------------------------------------
// Texture cache
// -----------------------------------------------------------------------------
struct TexCacheEntry
{
    char id[16];
    BYTE used;
    GfxTexture* pTex;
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

// AltanaView file/world context chain. FileContext/RuntimeContext are used
// only for chunk resolution; group transforms and 0x72 external values follow
// the Effect::transformRoot chain below. Callers must tolerate NULL members at
// every level.
struct ChunkList
{
    BYTE** chunks;
    int count;
};

struct FileContext
{
    ChunkList* chunkList;
};

// AltanaView transform context chain (Effect::runContext -> transformRoot ->
// transformContext -> owner). Layouts mirror the AltanaView structures.
struct GroupTransformEntry;

struct AltanaTransformTableOwner
{
    int reserved[6];
    const GroupTransformEntry* entries;
    const float* externalValue;
};

struct AltanaTransformContext
{
    int reserved[2];
    AltanaTransformTableOwner* owner;
    BYTE* slotsBase;
    int slotCount;
};

struct AltanaTransformRoot
{
    int reserved[3];
    AltanaTransformContext* transformContext;
};

struct RuntimeContext
{
    FileContext* contexts[256];
    int contextCount;
};

// Depth-sorted particle pointers built once before a group is drawn.
struct RenderList
{
    BYTE** particles;
    int count;
    int capacity;
};

#pragma pack(push, 1)
struct GroupTransformEntry
{
    BYTE slotIndex;          // +0x00
    BYTE reserved[0x0d];     // +0x01..+0x0d
    float tx, ty, tz;        // +0x0e, +0x12, +0x16
};
#pragma pack(pop)

struct EffectGroup
{
    // Source chunk (read-only, inside DAT) and owned copy of chunk+0x90..end
    BYTE*  chunk;
    BYTE*  payloadCopy;
    DWORD  payloadSize;
    BYTE*  list[4];                 // list1..list4 (inside payloadCopy)
    FFXIFile* file;
    DWORD  id;
    int    depth;
    // Group header
    float  durationSec, spawnPeriodSec;
    int    spawnCount;
    bool   flag79;
    // Particle layout (list2 type 1)
    int    extraBytes, particleStride;
    float  lifetimeSec;
    // Resolved references
    EffectElement* element;
    void*  pointTable;              // type 0x3E (0x4F)
    GfxTexture* overrideTex;        // type 0x20 (0x55)
    BYTE*  childChunk[MAX_EFFECT_CHILDREN];
    // Runtime state
    DWORD  groupFlags, blendFlags;
    float  anchor[3];
    float  groundValue;
    float  transform[16];
    float  frameAccum;
    float  spawnTimerSec;          // AltanaView group+0x50
    float  spawnNextSec;           // AltanaView group+0x58
    int    spawnCounter;
    bool   dying;
    bool   noAutoEnd;               // AltanaView group+0x5c (never auto-ends)
    bool   persistParticles;        // AltanaView group+0x5e (list4 0x05)
    bool   transformFromParent;     // AltanaView group+0x5d (skip 0x11 init)
    // Particles (contiguous buffer)
    BYTE*  particles;
    int    particleBytes;
    int    particleCap;
    int    particleCount;
    int    spawnBatchCount;
    // Child groups (owned)
    EffectGroup* children[MAX_EFFECT_CHILDREN];
    int    childCount;
    // Parent-particle fixed state block (DWORDs 0..0x41 = 0x108 bytes) copied
    // by list2 0x44 / 0x3C and list3 0x25 (AltanaView stores this at group+0xa0).
    BYTE   particleState[0x108];
    bool   hasParticleState;
    // AltanaView loader context (timeline Effect) / follow target state.
    Effect* runContext;
    DWORD  headerFlags;             // group chunk +0x10
    void*  followTarget;            // NULL in Palladium (no follow object)
    float  followPosOffset[3];
    float  followRotAdd[3];
    float  followScaleMul[3];
};

inline BYTE* ParticleAt(EffectGroup* g, int i) { return g->particles + i * g->particleStride; }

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
    RuntimeContext* worldContext;
    FileContext*    fileContext;
    Effect*         parentTimeline;
    float           startTimeSec;
    bool            targetScheduleEnabled;
    float           remainingTime;
    bool            done;
    AltanaTransformRoot* transformRoot;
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
#define P_DW_WEIGHTS  0x2F
#define P_DW_TEXCOLOR 0x33
#define P_DW_TEXPARAM 0x37
#define P_DW_DEPTH    0x3A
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
extern ID3D11Device*           g_pDevice;
extern ID3D11DeviceContext*    g_pContext;
extern IDXGISwapChain*         g_pSwapChain;
extern ID3D11RenderTargetView* g_pRTV;
extern ID3D11DepthStencilView* g_pDSV;
extern BOOL                    g_bSetupOK;
extern HWND                    g_hwndMain;
extern BOOL                    g_bD3DReady;

extern class EffectRenderer* g_pEffectRenderer;

extern IXAudio2*               g_pXAudio2;
extern IXAudio2MasteringVoice* g_pMasterVoice;
extern BOOL                    g_bDSOK;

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
bool EqualId16NoCase(const void* a, const void* b);
BYTE* FindTextureChunkById16(FFXIFile* file, const void* id16);

// effect_renderer texture cache
GfxTexture* CreatTex(LPSTR dat);
GfxTexture* FindCachedTexture(const void* id16);
BOOL RegisterTextureChunk(BYTE* payload);
GfxTexture* ResolveElementTexture(FFXIFile* sourceFile, const void* id16);

// effect_renderer
bool GfxIsReady();
void GfxSetViewProj(const D3DXMATRIX* view, const D3DXMATRIX* proj);
bool BuildAltanaCamera(D3DXMATRIX* outView, D3DXMATRIX* outProj);
bool GetEffectViewMatrix(D3DXMATRIX* outView);
void GetDefaultCameraForward(float out[3]);
void GfxBeginGroup();
void GfxSetGroupStates(DWORD groupFlags, DWORD blendFlags, bool overridePass);
void GfxEndGroup();
bool GfxDrawPrimitives(GfxVertexLayout layout, GfxTexture* texture,
                       const void* vertices, UINT vertexCount, UINT stride,
                       D3D11_PRIMITIVE_TOPOLOGY topology);
GfxTexture* CreateTextureFromDat(LPSTR dat);

// sound
BOOL InitSoundDS(HWND hwnd);
void CleanUpDS(void);
BOOL LoadSe(DWORD no, LPSTR filename);
WaveBuffer* ImgLoad(LPCSTR fname);
BOOL InitSoundElement(SoundElement* s, BYTE* chunk);
BOOL ParseSoundElement(SoundElement* s, FFXIFile* file, int id);
void SpawnSoundElement(Effect* e, int maxTime, int id);

// effect_data
void FreeGroupData(EffectGroup* g);
BOOL FreeEffect(Effect* e);
BOOL SetupMainChunk(Effect* e, BYTE* chunk);
void InitAltanaDefaultContext(Effect* e);
BOOL FindMainChunk(Effect* e, FFXIFile* file, DWORD id);
void SpawnSubEffect(Effect* e, int param, int id);
void EnumerateSchedules(FFXIFile* file);
void ChooseDefaultSchedule(void);
void RefreshScheduleCombo(void);
BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id);
BOOL ParseEffectGroupChunk(EffectGroup* g, BYTE* chunk);
EffectGroup* CreateChildGroupFromChunk(EffectGroup* parent, BYTE* chunk,
                                       float durationOverride, bool dormant);
void CreateEffectGroup(Effect* e, int duration, int id);

// effect_runtime
void SpawnParticle(EffectGroup* g);
BOOL ParticleFrameUpdate(EffectGroup* g, BYTE* p, float dt);
void GroupUpdate(EffectGroup* g, float dt);
void SyncChildTransform(EffectGroup* child, const float parentTransform[16]);
BOOL DrawEffectGroup(EffectGroup* g);
BOOL UpdateEffectFrame(Effect* e);
BOOL DrawEffectFrame(Effect* e);
const GroupTransformEntry* GetAltanaTransformEntry(EffectGroup* g, int index);
const D3DXMATRIX* GetAltanaSlotMatrix(EffectGroup* g, BYTE slotIndex);
float GetAltanaExternalValue(EffectGroup* g);
void BuildGroupTransform(EffectGroup* g, const GroupTransformEntry* entry,
                         const D3DXMATRIX* slot, D3DXMATRIX* out);
void InitGroupTransform(EffectGroup* g);
void GetCameraBasisAndEye(D3DXMATRIX* basis, float eye[3]);
void BuildParticleMatrix(EffectGroup* g, BYTE* p, bool viewBasis, bool groundCorrection);
bool ResolveRuntimeChunk(RuntimeContext* w, DWORD id, int type,
                         FileContext** outCtx, BYTE** outChunk);
void BuildRenderList(EffectGroup* g, RenderList* list,
                     const float cameraForward[3]);
void FreeRenderList(RenderList* list);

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
