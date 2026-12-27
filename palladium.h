#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <memory>
#include <new>
#include <vector>
#include <wrl/client.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <xaudio2.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include "dx11_math.h"
#include "chunk_view.h"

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
// Texture cache (owns the shader resource views; Clear() releases them)
// -----------------------------------------------------------------------------
#define MAX_TEXTURES 4096

class TextureCache
{
public:
    TextureCache() {}
    ~TextureCache() { Clear(); }

    TextureCache(const TextureCache&) = delete;
    TextureCache& operator=(const TextureCache&) = delete;

    void Clear();
    int Count() const { return (int)m_entries.size(); }
    GfxTexture* Find(const void* id16) const;
    bool Register(BYTE* payload, size_t payloadBytes);

private:
    struct Entry
    {
        char id[16];
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> tex;
    };
    std::vector<Entry> m_entries;
};

extern TextureCache g_textureCache;

// -----------------------------------------------------------------------------
// FFXIFile
// -----------------------------------------------------------------------------
struct FFXIFile
{
    char  filename[256];        // loaded DAT path
    SYSTEMTIME filetime;
    BYTE* pdat;                 // non-owning view of the loaded buffer
    DWORD dwSize;

    FFXIFile()
        : pdat(NULL), dwSize(0)
    {
        filename[0] = '\0';
        ZeroMemory(&filetime, sizeof(filetime));
    }
    ~FFXIFile() { Release(); }

    FFXIFile(const FFXIFile&) = delete;
    FFXIFile& operator=(const FFXIFile&) = delete;
    FFXIFile(FFXIFile&& other) noexcept;
    FFXIFile& operator=(FFXIFile&& other) noexcept;

    void Release();
    bool LoadFile();
    bool LoadDirect(const char* relPath);
    DATHEAD* FindChunk(DWORD id, int type);

private:
    std::unique_ptr<BYTE[]> m_ownedData;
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
    std::unique_ptr<WaveBuffer> wave; // +0x18
    int         started;    // +0x1c

    SoundElement();
    ~SoundElement();
    SoundElement(const SoundElement&) = delete;
    SoundElement& operator=(const SoundElement&) = delete;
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

union ChanWord { DWORD u; float f; const void* p; };
#define PARTICLE_BASE_BYTES 0x108

// Contiguous per-group particle storage (record stride >= PARTICLE_BASE_BYTES).
// Allocation is lazy: the storage starts empty and grows on the first spawn
// (initial 16 slots, doubling up to MAX_GROUP_PARTICLES).
class ParticleBuffer
{
public:
    ParticleBuffer() : m_stride(0), m_count(0) {}
    ParticleBuffer(const ParticleBuffer&) = delete;
    ParticleBuffer& operator=(const ParticleBuffer&) = delete;

    void Reset(int stride)
    {
        m_stride = (stride >= PARTICLE_BASE_BYTES) ? stride : 0;
        m_count = 0;
        std::vector<BYTE>().swap(m_data);
    }
    void Release()
    {
        m_stride = 0;
        m_count = 0;
        std::vector<BYTE>().swap(m_data);
    }
    void Clear() { m_count = 0; }

    int  Stride() const { return m_stride; }
    int  Capacity() const
    {
        return (m_stride > 0) ? (int)(m_data.size() / (size_t)m_stride) : 0;
    }
    int  Count() const { return m_count; }
    int  AllocatedBytes() const { return (int)m_data.size(); }
    BYTE* Data() { return m_data.empty() ? NULL : &m_data[0]; }
    const BYTE* Data() const { return m_data.empty() ? NULL : &m_data[0]; }

    BYTE* At(int index)
    {
        if (index < 0 || index >= m_count || m_stride <= 0) return NULL;
        return &m_data[(size_t)index * (size_t)m_stride];
    }
    const BYTE* At(int index) const
    {
        if (index < 0 || index >= m_count || m_stride <= 0) return NULL;
        return &m_data[(size_t)index * (size_t)m_stride];
    }
    void SetCount(int count)
    {
        if (count < 0) count = 0;
        if (count > Capacity()) count = Capacity();
        m_count = count;
    }
    bool EnsureLayout(int stride)
    {
        if (stride < PARTICLE_BASE_BYTES) return false;
        if (m_stride == stride) return true;
        if (m_stride == 0 && m_data.empty() && m_count == 0) {
            m_stride = stride;
            return true;
        }
        return false;
    }
    bool Reserve(int capacity)
    {
        if (m_stride < PARTICLE_BASE_BYTES) return capacity <= 0;
        if (capacity > MAX_GROUP_PARTICLES) capacity = MAX_GROUP_PARTICLES;
        if (capacity <= Capacity()) return true;
        m_data.resize((size_t)capacity * (size_t)m_stride, 0);
        return true;
    }
    BYTE* AppendSlot()
    {
        if (m_stride < PARTICLE_BASE_BYTES) return NULL;
        if (m_count >= Capacity()) {
            if (Capacity() >= MAX_GROUP_PARTICLES) return NULL;
            int newCap = Capacity() > 0 ? Capacity() * 2 : 16;
            if (newCap > MAX_GROUP_PARTICLES) newCap = MAX_GROUP_PARTICLES;
            if (!Reserve(newCap)) return NULL;
        }
        BYTE* p = &m_data[(size_t)m_count * (size_t)m_stride];
        ZeroMemory(p, (size_t)m_stride);
        m_count++;
        return p;
    }
    void Compact(const unsigned char* keep)
    {
        int old = m_count;
        int write = 0;
        for (int i = 0; i < old; i++) {
            if (keep && !keep[i]) continue;
            if (write != i) {
                memmove(&m_data[(size_t)write * (size_t)m_stride],
                        &m_data[(size_t)i * (size_t)m_stride],
                        (size_t)m_stride);
            }
            write++;
        }
        for (int i = write; i < old; i++)
            ZeroMemory(&m_data[(size_t)i * (size_t)m_stride], (size_t)m_stride);
        m_count = write;
    }
    static bool ChannelOk(int stride, int ch, int dwords)
    {
        if (ch < 0 || dwords < 0) return false;
        long long bytes = (long long)PARTICLE_BASE_BYTES +
                          (long long)(ch + dwords) * 4;
        return bytes <= stride;
    }
    ChanWord* ExtAt(int index, int ch, int dwords = 1)
    {
        if (!ChannelOk(m_stride, ch, dwords)) return NULL;
        BYTE* p = At(index);
        if (!p) return NULL;
        return (ChanWord*)(p + PARTICLE_BASE_BYTES) + ch;
    }

private:
    std::vector<BYTE> m_data;
    int m_stride;
    int m_count;
};

// Depth-sorted particle pointers built once before a group is drawn.
struct RenderList
{
    std::vector<BYTE*> particles;
    int Count() const { return (int)particles.size(); }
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
    BYTE*  chunk = NULL;
    BYTE*  payloadCopy = NULL;
    DWORD  payloadSize = 0;
    BYTE*  list[4] = { NULL, NULL, NULL, NULL }; // list1..list4 (inside payloadCopy)
    FFXIFile* file = NULL;
    DWORD  id = 0;
    int    depth = 0;
    // Group header
    float  durationSec = 0.0f;
    float  spawnPeriodSec = 0.0f;
    int    spawnCount = 0;
    bool   flag79 = false;
    // Particle layout (list2 type 1)
    int    extraBytes = 0;
    int    particleStride = 0;
    float  lifetimeSec = 0.0f;
    // Resolved references
    EffectElement* element = NULL;
    void*  pointTable = NULL;       // type 0x3E (0x4F)
    GfxTexture* overrideTex = NULL; // type 0x20 (0x55)
    std::vector<BYTE*> childChunk;  // referenced child chunks (dedupe)
    // Runtime state
    DWORD  groupFlags = 0;
    DWORD  blendFlags = 0;
    float  anchor[3] = {};
    float  groundValue = 0.0f;
    float  transform[16] = {};
    float  frameAccum = 0.0f;
    float  spawnTimerSec = 0.0f;    // AltanaView group+0x50
    float  spawnNextSec = 0.0f;     // AltanaView group+0x58
    int    spawnCounter = 0;
    bool   dying = false;
    bool   noAutoEnd = false;       // AltanaView group+0x5c (never auto-ends)
    bool   persistParticles = false; // AltanaView group+0x5e (list4 0x05)
    bool   transformFromParent = false; // AltanaView group+0x5d (skip 0x11 init)
    // Particles (contiguous buffer, lazy allocation)
    ParticleBuffer particles;
    int    spawnBatchCount = 0;
    // Child groups (owned by FreeGroupData)
    std::vector<EffectGroup*> children;
    // Parent-particle fixed state block (DWORDs 0..0x41 = 0x108 bytes) copied
    // by list2 0x44 / 0x3C and list3 0x25 (AltanaView stores this at group+0xa0).
    BYTE   particleState[0x108] = {};
    bool   hasParticleState = false;
    // AltanaView loader context (timeline Effect) / follow target state.
    Effect* runContext = NULL;
    DWORD  headerFlags = 0;         // group chunk +0x10
    void*  followTarget = NULL;     // NULL in Palladium (no follow object)
    float  followPosOffset[3] = {};
    float  followRotAdd[3] = {};
    float  followScaleMul[3] = {};
};

inline BYTE* ParticleAt(EffectGroup* g, int i)
{
    return g ? g->particles.At(i) : NULL;
}

struct Effect
{
    BYTE*        mainChunk = NULL;  // +0x000
    BYTE*        table04 = NULL;    // +0x004 (main + [main+0x20])
    BYTE*        timeline = NULL;   // +0x008 (main + [main+0x24])
    BYTE*        table0c = NULL;    // +0x00c (main + [main+0x28])
    int          eventTime = 0;     // +0x010
    int          mainValue = 0;     // +0x014 (main + [main+0x2c])
    FFXIFile*    file = NULL;       // +0x018
    std::vector<EffectGroup*> groups;     // owned by FreeEffect
    std::vector<Effect*>      subEffects; // owned by FreeEffect
    std::vector<SoundElement*> sounds;    // owned by FreeEffect
    int          frame = 0;         // +0xc28
    RuntimeContext* worldContext = NULL;
    FileContext*    fileContext = NULL;
    Effect*         parentTimeline = NULL;
    float           startTimeSec = 0.0f;
    bool            targetScheduleEnabled = false;
    float           remainingTime = 0.0f;
    bool            done = false;
    AltanaTransformRoot* transformRoot = NULL;
};

struct EffectDeleter
{
    void operator()(Effect* e) const;
};
typedef std::unique_ptr<Effect, EffectDeleter> EffectPtr;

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

extern TextureCache        g_textureCache;

extern FFXIFile            g_effectFile;
extern FFXIFile            g_sharedFile;
extern bool                g_sharedReady;
extern EffectPtr           g_pEffect;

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
ChunkView GetChunkView(const BYTE* chunk, const FFXIFile* owner);
bool EqualId16NoCase(const void* a, const void* b);
BYTE* FindTextureChunkById16(FFXIFile* file, const void* id16,
                             size_t* outPayloadBytes = NULL);

// effect_renderer texture data validation
struct TextureDatInfo
{
    UINT   width;
    UINT   height;
    DWORD  formatTag;
    const BYTE* pixelData; // DXT1/DXT3: pixel block start (NULL for palette)
    UINT   pitch;          // DXT: bytes per block row; palette: bytes per row
    BYTE   flags;          // chunk payload flag byte (chunk+0x10)
    BYTE   bitsPerPixel;   // palette formats: 8 or 4
    DWORD  paletteOffset;  // palette formats: offset from dat to palette DWORDs
    DWORD  indexOffset;    // palette formats: offset from dat to indices
};
bool ParseTextureDat(const BYTE* dat, size_t datBytes, BYTE flags,
                     TextureDatInfo* out);

// effect_renderer texture cache
GfxTexture* CreatTex(LPSTR dat, size_t datBytes, BYTE flags);
GfxTexture* FindCachedTexture(const void* id16);
BOOL RegisterTextureChunk(BYTE* payload, size_t payloadBytes);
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
GfxTexture* CreateTextureFromDat(LPSTR dat, size_t datBytes, BYTE flags);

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
void DestroyEffectGroup(EffectGroup*& g);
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
