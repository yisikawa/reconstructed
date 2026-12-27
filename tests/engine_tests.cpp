// Unit tests for pure Palladium channel-effect helpers.
// Built and run by tests/build_tests.bat.

#include "../effect_channel.h"
#include "../effect_elements.h"
#include <math.h>
#ifdef _DEBUG
#include <crtdbg.h>
#endif

// -----------------------------------------------------------------------------
// Stubs for globals normally defined in panel.cpp / palladium_main.cpp.
// Those translation units are not compiled into the test binary.
// -----------------------------------------------------------------------------
HWND g_hwndSchedule  = NULL;
bool g_panelUpdating = false;
HWND g_hwndMain      = NULL;

static int g_failures = 0;

static bool Approx(float a, float b)
{
    return fabsf(a - b) < 1e-3f;
}

// Lazy ParticleBuffer helper for hand-built test groups.
static BYTE* InitTestParticles(EffectGroup& g, int stride, int capacity)
{
    g.particleStride = stride;
    g.particles.Reset(stride);
    g.particles.Reserve(capacity);
    return g.particles.Data();
}

static bool TestRecHelpers()
{
    if (sizeof(ChanWord) != 4) return false;

    BYTE r[4] = {0x0B, 0x04, 0, 0};
    if (RecType(r) != 0x0B) return false;
    if (RecLen(r) != 16) return false;
    if (RecChannel(r) != 0) return false;

    DWORD w = (3u << 13) | (5u << 8) | 0x6A;
    BYTE r2[4];
    memcpy(r2, &w, sizeof(w));
    if (RecType(r2) != 0x6A) return false;
    if (RecLen(r2) != 20) return false;
    if (RecChannel(r2) != 3) return false;

    BYTE particle[0x200];
    memset(particle, 0, sizeof(particle));
    if (PARTICLE_BASE_BYTES != 0x108) return false;
    if ((BYTE*)ParticleExt(particle, 0) != particle + 0x108) return false;
    if ((BYTE*)ParticleExt(particle, 4) != particle + 0x108 + 4 * 4) return false;
    return true;
}

static bool TestEvalKeyframe()
{
    // AltanaView FUN_0040f820: pair 0 is the base; the first real key is at
    // +8. The first interval interpolates from *dest at oldRatio to that key.
    static const float k[] = {0.0f, 0.0f, 0.5f, 10.0f, 1.0f, 20.0f};

    ChanWord c;
    c.p = k;
    float v = 0.0f;
    EvalKeyframe(&c, &v, 0.0f, 0.25f, 1.0f);
    if (!Approx(v, 5.0f)) return false;
    v = 5.0f;
    EvalKeyframe(&c, &v, 0.25f, 0.5f, 1.0f);
    if (!Approx(v, 10.0f)) return false;
    v = 10.0f;
    EvalKeyframe(&c, &v, 0.5f, 1.0f, 1.0f);
    if (!Approx(v, 20.0f)) return false;

    // Initial value participates in the first interval (not zero-based).
    ChanWord cInit;
    cInit.p = k;
    v = 100.0f;
    EvalKeyframe(&cInit, &v, 0.0f, 0.25f, 1.0f);
    if (!Approx(v, 55.0f)) return false; // 100 + 0.5*(10-100)

    // Rotation channel factor pi applies to keyed values.
    ChanWord c2;
    c2.p = k;
    v = 0.0f;
    const float pi = 3.14159265f;
    EvalKeyframe(&c2, &v, 0.0f, 1.0f, pi);
    if (!Approx(v, 20.0f * pi)) return false;

    // NULL cursor/dest and equal ratios are no-ops.
    ChanWord c3;
    c3.p = NULL;
    v = 7.0f;
    EvalKeyframe(&c3, &v, 0.0f, 0.5f, 1.0f);
    if (!Approx(v, 7.0f)) return false;
    EvalKeyframe(NULL, &v, 0.0f, 0.5f, 1.0f);
    if (!Approx(v, 7.0f)) return false;
    EvalKeyframe(&c3, NULL, 0.0f, 0.5f, 1.0f);
    ChanWord c4;
    c4.p = k;
    v = 7.0f;
    EvalKeyframe(&c4, &v, 0.25f, 0.25f, 1.0f);
    if (!Approx(v, 7.0f)) return false;
    return true;
}

static bool TestColor()
{
    if (PackColorRGBA(1.0f, 0.5f, 0.0f, 1.0f) != 0xFFFF8000u) return false;
    if (PackColorRGBA(-1.0f, 2.0f, 1.5f, -0.5f) != 0x0000FFFFu) return false;
    if (PackColorRGBA(0.0f, 0.0f, 0.0f, 2.0f) != 0xFF000000u) return false;
    if (MulColor255(0xFFFFFFFFu, 0x80808080u) != 0xFFFFFFFFu) return false;
    if (MulColor255(0xFFFFFFFFu, 0xFFFFFFFFu) != 0xFFFFFFFFu) return false;
    if (MulColor255(0x80402010u, 0x80808080u) != 0x80402010u) return false;
    if (MulColor255(0x80402010u, 0x40404040u) != 0x40201008u) return false;
    if (MulColor255(0xFFFFFFFFu, 0x00000000u) != 0x00000000u) return false;
    return true;
}

static bool TestOverrideColorHelpers()
{
    // Pass-2 colour: RGB from TEXCOLOR, alpha = 2 * TEXCOLOR.a * particleAlpha.
    float tc[4] = {1.0f, 0.5f, 0.0f, 1.0f};
    if (PackOverrideColorRGBA(tc, 0.25f) != 0x80FF8000u) return false;
    float tcClamp[4] = {2.0f, -1.0f, 0.5f, 0.9f};
    if (PackOverrideColorRGBA(tcClamp, 1.0f) != 0xFFFF0080u) return false;
    if (PackOverrideColorRGBA(NULL, 1.0f) != 0u) return false;
    float tcShell[4] = {0.502f, 0.502f, 0.502f, 0.706f}; // Shell spe0 0x55 values
    DWORD c = PackOverrideColorRGBA(tcShell, 0.25f);
    if (((c >> 16) & 0xff) != 128 || ((c >> 8) & 0xff) != 128 || (c & 0xff) != 128) return false;
    if (((c >> 24) & 0xff) != 90) return false; // 2*0.706*0.25 = 0.353 -> 90

    // Per-vertex alpha: RGB replaced, alpha = min(255, (va*oa)>>7).
    if (ApplyOverrideColor(0xFF112233u, 0x80AABBCCu) != 0xFFAABBCCu) return false;
    if (ApplyOverrideColor(0x40112233u, 0x80AABBCCu) != 0x40AABBCCu) return false;
    if (ApplyOverrideColor(0xFF112233u, 0xFFFF0000u) != 0xFFFF0000u) return false;
    if (ApplyOverrideColor(0x00112233u, 0x80AABBCCu) != 0x00AABBCCu) return false;

    // Normal-derived UV: normalize, u = 2*nx*nz + 0.5, v = 2*ny*nz + 0.5.
    float u = 0.0f, v = 0.0f;
    OverrideUvFromNormal(0.0f, 0.0f, 2.0f, &u, &v);
    if (!Approx(u, 0.5f) || !Approx(v, 0.5f)) return false;
    OverrideUvFromNormal(0.5f, -0.5f, 1.0f, &u, &v);
    // nx=ny=0.5/sqrt(1.5)=k, nz=1/sqrt(1.5)=2k -> u=4k^2+0.5, v=-4k^2+0.5.
    float k = 0.5f / sqrtf(1.5f);
    if (!Approx(u, 4.0f * k * k + 0.5f)) return false;
    if (!Approx(v, -4.0f * k * k + 0.5f)) return false;
    OverrideUvFromNormal(0.0f, 0.0f, 0.0f, &u, &v);
    if (!Approx(u, 0.5f) || !Approx(v, 0.5f)) return false;
    return true;
}

// Ring element colour multiply (AltanaView FUN_00401f70): min(255,(a*b)>>7).
static bool TestRingColorMath()
{
    if (MulColor128(0x00000000u, 0xFFFFFFFFu) != 0x00000000u) return false;
    if (MulColor128(0xFFFFFFFFu, 0xFFFFFFFFu) != 0xFFFFFFFFu) return false;
    if (MulColor128(0x80808080u, 0x80808080u) != 0x80808080u) return false;
    // 255*128 = 0x7F80 -> >>7 = 255; 127*129 = 0x3FFF -> 127.
    if (MulColor128(0xFFFFFFFFu, 0x80808080u) != 0xFFFFFFFFu) return false;
    if (MulColor128(0x7F7F7F7Fu, 0x81818181u) != 0x7F7F7F7Fu) return false;
    // 192*192 = 0x9000 saturates, 128*128 = 0x4000 ->128, 64*64 ->32, 32*32 ->8.
    if (MulColor128(0xC0804020u, 0xC0804020u) != 0xFF802008u) return false;
    return true;
}

// Ring ElementCommand (AltanaView FUN_0040d0f0): reads the 0x3A payload
// buffer passed as rec+4: 3 floats (inner/mid/outer radius), 3 R/B-swapped
// colours at +0x10..+0x1B (rec+0x14..0x1C), and the side count byte at +0x20
// (rec+0x24). Sample values below come from ROM\10\9.DAT group 'prn0'.
static bool TestRingCommand()
{
    EffectElementRing ring;
    if (ring.m_sides != 8) return false;
    if (ring.m_radius[0] != 0.0f || ring.m_ringColor[0] != 0) return false;
    if (ring.ElementCommand(0) != FALSE) return false;

    BYTE rec[40];
    ZeroMemory(rec, sizeof(rec));
    rec[0] = 0x3A; rec[1] = 10;           // length 40 bytes
    *(float*)(rec + 4)  = 1.0f;
    *(float*)(rec + 8)  = 3.8f;
    *(float*)(rec + 12) = 6.4f;
    *(DWORD*)(rec + 0x14) = 0x00250021u;
    *(DWORD*)(rec + 0x18) = 0x80550d21u;
    *(DWORD*)(rec + 0x1C) = 0x00000000u;
    rec[0x24] = 8;

    if (ring.ElementCommand((DWORD)(UINT_PTR)(rec + 4)) != TRUE) return false;
    if (!Approx(ring.m_radius[0], 1.0f)) return false;
    if (!Approx(ring.m_radius[1], 3.8f)) return false;
    if (!Approx(ring.m_radius[2], 6.4f)) return false;
    if (ring.m_ringColor[0] != 0x00210025u) return false;
    if (ring.m_ringColor[1] != 0x80210d55u) return false;
    if (ring.m_ringColor[2] != 0x00000000u) return false;
    if (ring.m_sides != 8) return false;

    // Sides byte changes independently; rec+0x10 is skipped by AltanaView.
    rec[0x24] = 0x20;
    *(DWORD*)(rec + 0x10) = 0xDEADBEEFu;
    if (ring.ElementCommand((DWORD)(UINT_PTR)(rec + 4)) != TRUE) return false;
    if (ring.m_sides != 0x20) return false;
    if (!Approx(ring.m_radius[0], 1.0f)) return false;

    // Setup(NULL) restores AltanaView construction defaults (sides = 8).
    if (ring.Setup(NULL) != TRUE) return false;
    if (ring.m_sides != 8) return false;
    if (ring.m_radius[0] != 0.0f || ring.m_ringColor[0] != 0) return false;

    // ElementA/B/C ElementCommand are AltanaView FUN_00428130 (no-op).
    EffectElementA a;
    EffectElementB b;
    EffectElementC c;
    if (a.ElementCommand(0x12345678u) != TRUE) return false;
    if (b.ElementCommand(0x12345678u) != TRUE) return false;
    if (c.ElementCommand(0x12345678u) != TRUE) return false;
    return true;
}

// Ring geometry (AltanaView FUN_0040d160): per particle 4*sides+6 vertices
// forming two triangle strips (R0-R1 and R1-R2) closed around the circle.
static bool TestRingVertices()
{
    const float radius[3] = {1.0f, 2.0f, 3.0f};
    const DWORD ringColor[3] = {0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu};
    RingVertex v[64];

    D3DXMATRIX world;
    D3DXMatrixIdentity(&world);
    int n = BuildRingVertices(4, radius, ringColor, &world, 0xFFFFFFFFu, v, 64);
    if (n != 4 * 4 + 6) return false; // 22 vertices
    if (memcmp(&v[0], &v[1], sizeof(RingVertex)) != 0) return false;

    // i=0: index 1 = R0 (1,0), index 2 = R1 (2,0)
    if (!Approx(v[1].x, 1.0f) || !Approx(v[1].y, 0.0f)) return false;
    if (v[1].color != 0xFFFF0000u) return false;
    if (!Approx(v[2].x, 2.0f) || !Approx(v[2].y, 0.0f)) return false;
    if (v[2].color != 0xFF00FF00u) return false;
    // i=1 (90 deg): index 3 = R0 (0,1), index 4 = R1 (0,2)
    if (!Approx(v[3].x, 0.0f) || !Approx(v[3].y, 1.0f)) return false;
    if (!Approx(v[4].x, 0.0f) || !Approx(v[4].y, 2.0f)) return false;
    // i=sides (2pi): index 9 = R0 back at (1,0)
    if (!Approx(v[9].x, 1.0f) || !Approx(v[9].y, 0.0f)) return false;
    // Second strip starts at index 2*4+3 = 11: R1 then R2 at angle 0.
    if (!Approx(v[11].x, 2.0f) || !Approx(v[11].y, 0.0f)) return false;
    if (v[11].color != 0xFF00FF00u) return false;
    if (!Approx(v[12].x, 3.0f) || !Approx(v[12].y, 0.0f)) return false;
    if (v[12].color != 0xFF0000FFu) return false;
    // Final vertex duplicates the last R2 vertex (R2 at 2pi).
    if (memcmp(&v[21], &v[20], sizeof(RingVertex)) != 0) return false;
    if (!Approx(v[20].x, 3.0f) || !Approx(v[20].y, 0.0f)) return false;

    // Vertex colours multiply particle colour by each ring colour
    // (0x401f70). particle alpha 0x80 doubled=0xFF stays 255 with ring alpha 0xFF.
    DWORD pc = 0xFF808080u;
    n = BuildRingVertices(4, radius, ringColor, &world, pc, v, 64);
    if (n != 22) return false;
    // A: 255*255 -> 255; R: 128*255=0x7F80 -> 255; G/B: 128*0 -> 0.
    if (v[1].color != 0xFFFF0000u) return false;
    if (v[2].color != 0xFF00FF00u) return false;
    if (v[12].color != 0xFF0000FFu) return false;

    // Translation matrix (AltanaView transforms by the particle matrix +0x10).
    D3DXMATRIX tr;
    D3DXMatrixTranslation(&tr, 10.0f, 20.0f, 30.0f);
    n = BuildRingVertices(4, radius, ringColor, &tr, 0xFFFFFFFFu, v, 64);
    if (n != 22) return false;
    if (!Approx(v[1].x, 11.0f) || !Approx(v[1].y, 20.0f) || !Approx(v[1].z, 30.0f)) return false;

    // NULL world means identity.
    n = BuildRingVertices(4, radius, ringColor, NULL, 0xFFFFFFFFu, v, 64);
    if (n != 22 || !Approx(v[1].x, 1.0f) || !Approx(v[1].y, 0.0f)) return false;

    // Degenerate inputs are rejected safely.
    if (BuildRingVertices(0, radius, ringColor, NULL, 0xFFFFFFFFu, v, 64) != 0) return false;
    if (BuildRingVertices(4, radius, ringColor, NULL, 0xFFFFFFFFu, v, 21) != 0) return false;
    return true;
}

// Build a 32-byte synthetic DAT: root (type=1, next=1) + one chunk at +16.
static BYTE* MakeSyntheticDat(DWORD chunkId, int chunkType)
{
    BYTE* buf = new BYTE[32];
    ZeroMemory(buf, 32);
    *(DWORD*)(buf + 4)  = 1u | (1u << 7);   // root: type 1, next 1
    *(DWORD*)(buf + 16) = chunkId;          // chunk at +16
    *(DWORD*)(buf + 20) = (DWORD)chunkType; // type, next 0
    return buf;
}

static bool TestFindChunkFallback()
{
    BYTE* pbuf = MakeSyntheticDat(0x4D495250u, 0x1f); // "PRIM"
    BYTE* sbuf = MakeSyntheticDat(0x52414853u, 0x1f); // "SHAR"

    FFXIFile primary, shared;
    primary.pdat = pbuf; primary.dwSize = 32;
    shared.pdat  = sbuf; shared.dwSize  = 32;

    BYTE*  savedPdat  = g_sharedFile.pdat;
    DWORD  savedSize  = g_sharedFile.dwSize;
    bool   savedReady = g_sharedReady;
    g_sharedFile.pdat = shared.pdat;
    g_sharedFile.dwSize = shared.dwSize;
    g_sharedReady = true;

    bool ok = true;
    FFXIFile* used = NULL;
    DATHEAD* h = FindChunkFallback(&primary, 0x4D495250u, 0x1f, &used);
    if (!h || (BYTE*)h != pbuf + 16 || used != &primary) ok = false;

    used = NULL;
    h = FindChunkFallback(&primary, 0x52414853u, 0x1f, &used);
    if (!h || (BYTE*)h != sbuf + 16 || used != &g_sharedFile) ok = false;

    used = NULL;
    h = FindChunkFallback(&primary, 0x4E4F4E45u, 0x1f, &used);
    if (h != NULL) ok = false;

    g_sharedFile.pdat = savedPdat;
    g_sharedFile.dwSize = savedSize;
    g_sharedReady = savedReady;
    primary.pdat = NULL; primary.dwSize = 0;
    shared.pdat = NULL;  shared.dwSize = 0;
    delete[] pbuf;
    delete[] sbuf;
    return ok;
}

static bool TestFindTextureChunkById16()
{
    BYTE buf[64];
    ZeroMemory(buf, sizeof(buf));
    *(DWORD*)(buf + 4)  = 1u | (1u << 7);       // root: type 1, next 1
    *(DWORD*)(buf + 16) = 0x44495056u;          // chunk fourcc
    *(DWORD*)(buf + 20) = 0x20u | (3u << 7);    // type 0x20, next 3 (0x30 bytes)
    BYTE* payload = buf + 32;                   // chunk + 0x10
    payload[0] = 0xA1;
    memcpy(payload + 1, "hit3    hit30   ", 16);

    FFXIFile f;
    f.pdat = buf; f.dwSize = sizeof(buf);
    bool ok = true;
    size_t payloadBytes = 0;
    if (FindTextureChunkById16(&f, "hit3    hit30   ", &payloadBytes) != payload) ok = false;
    if (payloadBytes != 0x20) ok = false;
    if (FindTextureChunkById16(&f, "HIT3    HIT30   ") != payload) ok = false;
    if (FindTextureChunkById16(&f, "hit3    hit31   ") != NULL) ok = false;
    BYTE zero[16]; ZeroMemory(zero, sizeof(zero));
    if (FindTextureChunkById16(&f, zero) != NULL) ok = false;
    if (!EqualId16NoCase("hit3    hit30   ", "HIT3    HIT30   ")) ok = false;

    // Declared chunk extent must stay within the file.
    *(DWORD*)(buf + 20) = 0x20u | (4u << 7); // 0x40 bytes -> exceeds buf
    if (FindTextureChunkById16(&f, "hit3    hit30   ") != NULL) ok = false;

    *(DWORD*)(buf + 20) = 0x1Fu | (3u << 7); // non-0x20 chunk must not match
    if (FindTextureChunkById16(&f, "hit3    hit30   ") != NULL) ok = false;
    f.pdat = NULL; f.dwSize = 0;
    return ok;
}

static bool TestChunkViewBounds()
{
    BYTE buf[64];
    ZeroMemory(buf, sizeof(buf));
    *(DWORD*)(buf + 4)  = 1u | (1u << 7);
    *(DWORD*)(buf + 16) = 0x44495056u;
    *(DWORD*)(buf + 20) = 0x20u | (3u << 7);

    FFXIFile f;
    f.pdat = buf; f.dwSize = sizeof(buf);
    bool ok = true;

    ChunkView root = GetChunkView(buf, &f);
    if (!root.IsValid() || root.size != 16) ok = false;
    ChunkView sub = GetChunkView(buf + 16, &f);
    if (!sub.IsValid() || sub.size != 0x30) ok = false;

    DWORD v = 0;
    if (!ChunkRead(sub, 0x0c, &v)) ok = false;
    if (!ChunkRead(sub, 0x2c, &v)) ok = false; // 4 bytes at 0x2c..0x2f is valid
    if (ChunkRead(sub, 0x2d, &v)) ok = false;  // extends past 0x30

    // Owner bounds: truncated file must reject a chunk extending past it.
    FFXIFile truncFile;
    truncFile.pdat = buf; truncFile.dwSize = 40;
    if (GetChunkView(buf + 16, &truncFile).IsValid()) ok = false;

    // Malformed next (0) has no extent.
    BYTE zeroLen[32];
    ZeroMemory(zeroLen, sizeof(zeroLen));
    *(DWORD*)(zeroLen + 4) = 0x20u; // next == 0
    if (GetChunkView(zeroLen, NULL).IsValid()) ok = false;

    // FindChunk must not read past a truncated file.
    DATHEAD* h = truncFile.FindChunk(0x44495056u, 0x20);
    if (!h) ok = false;
    DATHEAD* missing = truncFile.FindChunk(0x4E4F4E45u, 0x20);
    if (missing) ok = false;

    f.pdat = NULL; f.dwSize = 0;
    truncFile.pdat = NULL; truncFile.dwSize = 0;
    return ok;
}

static bool TestTextureDatBounds()
{
    TextureDatInfo info;
    BYTE dat[0x34 + 1024];
    ZeroMemory(dat, sizeof(dat));
    UINT w = 32, h = 32;
    DWORD tagDxt3 = 'DXT3';
    memcpy(dat + 4, &w, sizeof(w));
    memcpy(dat + 8, &h, sizeof(h));
    memcpy(dat + 0x28, &tagDxt3, sizeof(tagDxt3));

    bool ok = true;
    if (!ParseTextureDat(dat, sizeof(dat), 0xA1, &info)) ok = false;
    if (info.width != 32 || info.height != 32 || info.formatTag != 'DXT3') ok = false;
    if (info.pixelData != dat + 0x34 || info.pitch != 128) ok = false;
    if (ParseTextureDat(dat, sizeof(dat) - 1, 0xA1, &info)) ok = false; // one byte short
    if (ParseTextureDat(dat, 0x30, 0xA1, &info)) ok = false;
    if (ParseTextureDat(NULL, sizeof(dat), 0xA1, &info)) ok = false;
    if (ParseTextureDat(dat, sizeof(dat), 0xB1, &info)) ok = false; // palette flag on DXT layout must fail

    BYTE dxt1[0x34 + 8]; // 4x4 DXT1 -> 8 bytes
    ZeroMemory(dxt1, sizeof(dxt1));
    UINT w4 = 4, h4 = 4;
    DWORD tagDxt1 = 'DXT1';
    memcpy(dxt1 + 4, &w4, sizeof(w4));
    memcpy(dxt1 + 8, &h4, sizeof(h4));
    memcpy(dxt1 + 0x28, &tagDxt1, sizeof(tagDxt1));
    if (!ParseTextureDat(dxt1, sizeof(dxt1), 0xA1, &info)) ok = false;
    if (info.pitch != 8 || ParseTextureDat(dxt1, sizeof(dxt1) - 1, 0xA1, &info)) ok = false;

    // Palette flag 0xB1 (bit5 set): palette starts at dat+0x2C, indices at +0x42C.
    BYTE palB1[0x42c + 4];
    ZeroMemory(palB1, sizeof(palB1));
    UINT w2 = 2, h2 = 2;
    short bpp8 = 8;
    memcpy(palB1 + 4, &w2, sizeof(w2));
    memcpy(palB1 + 8, &h2, sizeof(h2));
    memcpy(palB1 + 0x0e, &bpp8, sizeof(bpp8));
    if (!ParseTextureDat(palB1, sizeof(palB1), 0xB1, &info)) ok = false;
    if (info.paletteOffset != 0x2c || info.indexOffset != 0x42c || info.bitsPerPixel != 8) ok = false;
    if (info.pixelData != NULL || ParseTextureDat(palB1, sizeof(palB1) - 1, 0xB1, &info)) ok = false;

    // Palette flag without bit5: palette starts at dat+0x28, indices at +0x428.
    BYTE pal91[0x428 + 4];
    ZeroMemory(pal91, sizeof(pal91));
    memcpy(pal91 + 4, &w2, sizeof(w2));
    memcpy(pal91 + 8, &h2, sizeof(h2));
    memcpy(pal91 + 0x0e, &bpp8, sizeof(bpp8));
    if (!ParseTextureDat(pal91, sizeof(pal91), 0x91, &info)) ok = false;
    if (info.paletteOffset != 0x28 || info.indexOffset != 0x428) ok = false;

    // 4bpp palette: 16-entry palette, nibble-packed indices.
    BYTE pal4[0x28 + 0x40 + 2]; // flag 0x91 -> palette at 0x28 (0x40 bytes), 2x2 indices = 2 bytes
    ZeroMemory(pal4, sizeof(pal4));
    short bpp4 = 4;
    memcpy(pal4 + 4, &w2, sizeof(w2));
    memcpy(pal4 + 8, &h2, sizeof(h2));
    memcpy(pal4 + 0x0e, &bpp4, sizeof(bpp4));
    if (!ParseTextureDat(pal4, sizeof(pal4), 0x91, &info)) ok = false;
    if (info.bitsPerPixel != 4 || info.indexOffset != 0x68) ok = false;
    return ok;
}

static bool TestElementSetupBounds()
{
    BYTE chunk[0x60];
    ZeroMemory(chunk, sizeof(chunk));

    // ElementA: declared vertex array extends past the chunk.
    *(DWORD*)(chunk + 4) = 0x1Fu | (4u << 7); // 0x40-byte chunk
    chunk[0x14] = 0;   // numTex
    chunk[0x15] = 0;   // numGroups
    *(short*)(chunk + 0x16) = 1; // 3 vertices -> 108 bytes past 0x1e
    EffectElementA a;
    if (a.Setup(chunk) != FALSE) return false;

    // ElementB: LOD block exceeds the chunk.
    ZeroMemory(chunk, sizeof(chunk));
    *(DWORD*)(chunk + 4) = 0x21u | (3u << 7); // 0x30-byte chunk
    *(WORD*)(chunk + 0x12) = 1;               // numLod
    *(short*)(chunk + 0x2a) = 1;              // count at block+2
    EffectElementB b;
    if (b.Setup(chunk) != FALSE) return false;

    // ElementC: morph vertex tables exceed the chunk.
    ZeroMemory(chunk, sizeof(chunk));
    *(DWORD*)(chunk + 4) = 0x25u | (4u << 7); // 0x40-byte chunk
    chunk[0x12] = 2;                          // weightCount
    *(WORD*)(chunk + 0x14) = 2;               // w2c
    *(WORD*)(chunk + 0x16) = 2;               // w2e
    *(WORD*)(chunk + 0x1a) = 1;               // triCount
    EffectElementC c;
    if (c.Setup(chunk) != FALSE) return false;

    // Valid minimal ElementC still succeeds.
    BYTE good[0x200];
    ZeroMemory(good, sizeof(good));
    *(DWORD*)(good + 4) = 0x25u | ((0x200u / 16u) << 7);
    good[0x12] = 1;
    *(WORD*)(good + 0x14) = 1;
    *(WORD*)(good + 0x16) = 1;
    *(WORD*)(good + 0x1a) = 1;
    if (c.Setup(good) != TRUE) return false;
    return true;
}

static bool TestElementALayout()
{
    // ElementA: chunk+0x16 is the total triangle count, the per-entry
    // triangle counts start at 0x18 (AltanaView FUN_0040b9d0), texture IDs
    // follow the counts, and vertex data follows the texture IDs.
    const DWORD chunkSize = 0x400;
    BYTE* chunk = new BYTE[chunkSize];
    ZeroMemory(chunk, chunkSize);
    *(DWORD*)(chunk + 4) = 0x1Fu | ((chunkSize / 16u) << 7);
    chunk[0x14] = 2;                 // numTex
    chunk[0x15] = 1;                 // numGroups
    *(short*)(chunk + 0x16) = 4;     // total triangles
    *(short*)(chunk + 0x18) = 1;
    *(short*)(chunk + 0x1a) = 2;
    *(short*)(chunk + 0x1c) = 1;
    memcpy(chunk + 0x1e, "tex0            ", 16);
    memcpy(chunk + 0x2e, "tex1            ", 16);

    EffectElementA a;
    bool pass = true;
    if (a.Setup(chunk) != TRUE) pass = false;
    if (a.m_vertexCount != 12) pass = false;
    if (a.m_numTex != 2 || a.m_numGroups != 1) pass = false;
    if (a.m_counts.size() != 3 || a.m_counts[0] != 1 ||
        a.m_counts[1] != 2 || a.m_counts[2] != 1) pass = false;
    if (a.m_textures.size() != 2) pass = false;
    if (a.m_vertices != (D3DTEXVERTEX*)(chunk + 0x3e)) pass = false;
    delete[] chunk;

    // siha-style layout: 2 entries (1 tex + 1 group), zero padding at 0x1c,
    // texture ID at 0x1e and vertices at 0x2e.
    BYTE chunk2[0x400];
    ZeroMemory(chunk2, sizeof(chunk2));
    *(DWORD*)(chunk2 + 4) = 0x1Fu | ((DWORD)(sizeof(chunk2) / 16u) << 7);
    chunk2[0x14] = 1;
    chunk2[0x15] = 1;
    *(short*)(chunk2 + 0x16) = 2;
    *(short*)(chunk2 + 0x18) = 1;
    *(short*)(chunk2 + 0x1a) = 1;
    memcpy(chunk2 + 0x1e, "tex0            ", 16);
    EffectElementA b;
    if (b.Setup(chunk2) != TRUE) pass = false;
    if (b.m_counts.size() != 2 || b.m_counts[0] != 1 || b.m_counts[1] != 1) pass = false;
    if (b.m_vertices != (D3DTEXVERTEX*)(chunk2 + 0x2e)) pass = false;
    return pass;
}

static bool TestElementSourceFile()
{
    FFXIFile shared;
    EffectElementC el;
    if (el.m_sourceFile != NULL) return false;
    el.SetSourceFile(&shared);
    if (el.m_sourceFile != &shared) return false;
    return true;
}

static bool TestRemapPayload()
{
    BYTE payload[0x100];
    for (int i = 0; i < 0x100; i++) payload[i] = (BYTE)i;

    if (RemapPayloadOffset(payload, 0x100, 0x90) != payload) return false;
    if (RemapPayloadOffset(payload, 0x100, 0x90 + 0xFF) != NULL) return false;
    if (RemapPayloadOffset(payload, 0x100, 0x8F) != NULL) return false;
    if (RemapPayloadOffset(payload, 0x100, 0x90 + 0x0F) != payload + 0x0F) return false;

    BYTE buf[32];
    ZeroMemory(buf, sizeof(buf));
    buf[0] = 0x1E; buf[1] = 0x01;  // type 0x1E, len 4
    buf[4] = 0x00; buf[5] = 0x01;  // terminator-like record
    const BYTE* rec = buf;
    if (!AdvanceRecord(&rec, buf, buf + sizeof(buf))) return false;
    if (rec != buf + 4) return false;

    // len 0 -> false and *rec unchanged
    BYTE bad[16];
    ZeroMemory(bad, sizeof(bad));
    bad[0] = 0x02; bad[1] = 0x00;
    rec = bad;
    if (AdvanceRecord(&rec, bad, bad + sizeof(bad))) return false;
    if (rec != bad) return false;

    // record extends past listEnd -> false and *rec unchanged
    BYTE over[16];
    ZeroMemory(over, sizeof(over));
    over[0] = 0x02; over[1] = 0x08; // len 32 > 16
    rec = over;
    if (AdvanceRecord(&rec, over, over + sizeof(over))) return false;
    if (rec != over) return false;

    over[8] = 0x02; over[9] = 0x04; // len 16, starts at offset 8 -> 24 > 16
    rec = over + 8;
    if (AdvanceRecord(&rec, over, over + sizeof(over))) return false;
    if (rec != over + 8) return false;
    return true;
}

// Synthetic DAT: root (type 1, next 1) + one chunk at +16 of chunkSize bytes.
static BYTE* MakeDatWithGroupChunk(DWORD chunkId, DWORD chunkSize, BYTE** chunkOut)
{
    DWORD total = 16 + chunkSize;
    BYTE* buf = new BYTE[total];
    ZeroMemory(buf, total);
    *(DWORD*)(buf + 0) = 0x746F6F72u;        // 'root'
    *(DWORD*)(buf + 4) = 1u | (1u << 7);     // root: type 1, next 1
    BYTE* c = buf + 16;
    *(DWORD*)(c + 0) = chunkId;
    *(DWORD*)(c + 4) = 5u | ((chunkSize / 16) << 7); // type 5, size = chunkSize
    if (chunkOut) *chunkOut = c;
    return buf;
}

static bool TestLoadGroupBasic()
{
    const DWORD chunkSize = 0x100;
    const DWORD id = 0x31707267u; // 'grp1'
    DWORD total = 16 + chunkSize;
    BYTE* chunk = NULL;
    BYTE* dat = MakeDatWithGroupChunk(id, chunkSize, &chunk);
    BYTE* before = new BYTE[total];

    *(WORD*)(chunk + 0x76) = 59;
    chunk[0x78] = 1;
    chunk[0x79] = 0x10;
    *(DWORD*)(chunk + 0x80) = 0x90;  // list1: empty terminator at payload start
    *(DWORD*)(chunk + 0x84) = 0x94;  // list2: type 1 record at 0x94
    *(DWORD*)(chunk + 0x88) = 0xBC;  // list3: empty terminator
    *(DWORD*)(chunk + 0x8C) = 0xC0;  // list4: empty terminator

    BYTE* rec = chunk + 0x94;
    rec[0] = 1;                        // type 1
    rec[1] = 9;                        // length = 36 bytes
    memcpy(rec + 0x0C, "nulp", 4);
    *(DWORD*)(rec + 4) = 0x01000000u;  // groupFlags
    *(float*)(rec + 0x14) = 1.5f;
    *(float*)(rec + 0x18) = -2.0f;
    *(float*)(rec + 0x1C) = 3.25f;
    rec[0x20] = 8;                     // extraBytes
    rec[0x21] = 0x57;                  // kind nulp (no element)
    *(WORD*)(rec + 0x22) = 120;        // lifetime frames
    ZeroMemory(rec + 36, 4);           // list2 terminator

    memcpy(before, dat, total);

    FFXIFile file;
    file.pdat = dat;
    file.dwSize = total;

    EffectGroup g;
    BOOL ok = LoadEffectGroup(&g, &file, (int)id);

    bool pass = true;
    if (ok != TRUE) pass = false;
    if (!Approx(g.spawnPeriodSec, 1.0f)) pass = false;
    if (g.spawnCount != 2) pass = false;
    if (!g.flag79) pass = false;
    if (g.extraBytes != 8) pass = false;
    if (g.particleStride != 0x110) pass = false;
    if (!Approx(g.lifetimeSec, 2.0f)) pass = false;
    // Lazy ParticleBuffer: layout known, no allocation until the first spawn.
    if (g.particles.Stride() != 0x110) pass = false;
    if (g.particles.Capacity() != 0) pass = false;
    if (g.particles.Data() != NULL) pass = false;
    if (g.list[1] != g.payloadCopy + (0x94 - 0x90)) pass = false;
    if (g.chunk != chunk) pass = false;
    if (g.file != &file) pass = false;
    if (g.id != id) pass = false;
    if (g.depth != 0) pass = false;
    if (g.groupFlags != 0x01000000u) pass = false;
    if (!Approx(g.anchor[0], 1.5f) || !Approx(g.anchor[1], -2.0f) || !Approx(g.anchor[2], 3.25f)) pass = false;
    if (memcmp(before, dat, total) != 0) pass = false; // source DAT untouched

    FreeGroupData(&g);
    if (g.particles.Data() != NULL || g.particles.Stride() != 0 ||
        g.payloadCopy != NULL) pass = false;

    file.pdat = NULL; file.dwSize = 0;
    delete[] before;
    delete[] dat;
    return pass;
}

static bool TestLoadGroupMalformed()
{
    const DWORD chunkSize = 0x100;
    const DWORD id = 0x31646162u; // 'bad1'
    DWORD total = 16 + chunkSize;
    BYTE* chunk = NULL;
    BYTE* dat = MakeDatWithGroupChunk(id, chunkSize, &chunk);

    BYTE* payload = chunk + 0x90;
    *(DWORD*)(chunk + 0x80) = 0x10;   // list1: below 0x90 -> invalid
    *(DWORD*)(chunk + 0x84) = 0x200;  // list2: beyond chunkSize -> invalid
    *(DWORD*)(chunk + 0x88) = 0x90;   // list3: payload start: type 2, len 0
    *(DWORD*)(chunk + 0x8C) = 0xC0;   // list4: 0x05 len 4 then overrun

    payload[0] = 0x02;
    payload[1] = 0x00;                // zero-length record

    BYTE* l4 = chunk + 0xC0;
    l4[0] = 0x05; l4[1] = 0x01;       // type 5, len 4 -> persistParticles = true
    l4[4] = 0x05; l4[5] = 0x1F;       // type 5, len 124 -> past chunk end

    FFXIFile file;
    file.pdat = dat;
    file.dwSize = total;

    EffectGroup g;
    BOOL ok = LoadEffectGroup(&g, &file, (int)id);

    bool pass = true;
    if (ok != TRUE) pass = false;
    if (!g.list[0] || RecType(g.list[0]) != 0) pass = false; // terminator record
    if (!g.list[1] || RecType(g.list[1]) != 0) pass = false;
    if (g.list[2] != g.payloadCopy) pass = false;
    if (g.list[2] && RecLen(g.list[2]) != 0) pass = false;
    if (!g.persistParticles) pass = false;
    if (g.particles.Data() != NULL) pass = false;
    if (g.particles.Capacity() != 0) pass = false;
    if (g.element != NULL) pass = false;
    if ((int)g.children.size() != 0) pass = false;

    FreeGroupData(&g);
    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    return pass;
}

// Group chunk with list2 = [type 1 kind 0x24 id 'ring'][0x3A payload].
// Verifies kind 0x24 + id 'ring' creates EffectElementRing and list2 0x3A
// invokes ElementCommand with the rec+4 pointer.
static BYTE* MakeRingDat(DWORD chunkId, DWORD elemId, BYTE** chunkOut)
{
    const DWORD chunkSize = 0x100;
    BYTE* chunk = NULL;
    BYTE* dat = MakeDatWithGroupChunk(chunkId, chunkSize, &chunk);
    ZeroMemory(chunk + 0x90, chunkSize - 0x90);
    *(WORD*)(chunk + 0x76) = 59;
    chunk[0x78] = 0;
    chunk[0x79] = 0;
    *(DWORD*)(chunk + 0x80) = 0x90;  // list1 terminator
    *(DWORD*)(chunk + 0x84) = 0x94;  // list2
    *(DWORD*)(chunk + 0x88) = 0xF0;  // list3 terminator
    *(DWORD*)(chunk + 0x8C) = 0xF4;  // list4 terminator

    BYTE* r = chunk + 0x94;          // type 1 (48 bytes)
    r[0] = 1; r[1] = 12;
    memcpy(r + 0x0C, &elemId, 4);
    *(DWORD*)(r + 4) = 0x01000000u;
    *(float*)(r + 0x14) = 1.5f;
    r[0x20] = 0;
    r[0x21] = 0x24;
    *(WORD*)(r + 0x22) = 120;

    BYTE* s = chunk + 0xC4;          // 0x3A (40 bytes)
    s[0] = 0x3A; s[1] = 10;
    *(float*)(s + 4)  = 1.0f;
    *(float*)(s + 8)  = 2.0f;
    *(float*)(s + 12) = 3.0f;
    *(DWORD*)(s + 0x14) = 0x00250021u;
    *(DWORD*)(s + 0x18) = 0x80550d21u;
    *(DWORD*)(s + 0x1C) = 0x00000000u;
    s[0x24] = 0x14;                  // 20 sides
    // list2 terminator at 0xEC is already zeroed.
    if (chunkOut) *chunkOut = chunk;
    return dat;
}

static bool TestLoadGroupRing()
{
    const DWORD id = 0x31727067u; // 'grp1'
    BYTE* chunk = NULL;
    BYTE* dat = MakeRingDat(id, 0x676E6972u /* 'ring' */, &chunk);
    FFXIFile file;
    file.pdat = dat;
    file.dwSize = 16 + 0x100;

    EffectGroup g;
    BOOL ok = LoadEffectGroup(&g, &file, (int)id);
    bool pass = (ok == TRUE && g.element != NULL);
    EffectElementRing* ring = pass ? dynamic_cast<EffectElementRing*>(g.element) : NULL;
    if (pass && !ring) pass = false;
    if (pass) {
        if (ring->m_sides != 0x14) pass = false;
        if (!Approx(ring->m_radius[0], 1.0f) || !Approx(ring->m_radius[1], 2.0f) ||
            !Approx(ring->m_radius[2], 3.0f)) pass = false;
        if (ring->m_ringColor[0] != 0x00210025u) pass = false;
        if (ring->m_ringColor[1] != 0x80210D55u) pass = false;
        if (ring->m_sourceFile != &file) pass = false;
    }
    FreeGroupData(&g);

    // kind 0x24 with a non-'ring' id creates no element.
    BYTE* dat2 = MakeRingDat(id, 0x78787878u /* 'xxxx' */, &chunk);
    file.pdat = dat2;
    file.dwSize = 16 + 0x100;
    ok = LoadEffectGroup(&g, &file, (int)id);
    if (ok != TRUE || g.element != NULL) pass = false;
    FreeGroupData(&g);

    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    delete[] dat2;
    return pass;
}

// Write a list2 record header at buf: type, channel (DWORD offset from ext
// start) and byte length (multiple of 4, up to 124).
static void MakeList2Rec(BYTE* buf, int type, int ch, int lenBytes)
{
    DWORD w = (DWORD)type | ((DWORD)(lenBytes / 4) << 8) | ((DWORD)ch << 13);
    memcpy(buf, &w, 4);
}

static bool TestSpawnChannelInit()
{
    BYTE payload[32];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x02, 1, 16);
    *(float*)(payload + 4)  = 1.0f;
    *(float*)(payload + 8)  = 2.0f;
    *(float*)(payload + 12) = 3.0f;
    // terminator record at +16 is already zeroed

    const int stride = PARTICLE_BASE_BYTES + 0x40;
    BYTE* particles = NULL;

    EffectGroup g;
    g.id = 0x11223344u;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x40;
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 4);
    memset(particles, 0xAA, 4 * stride); // verify AppendSlot zeroes the new slot
    for (int i = 0; i < 16; i++) g.transform[i] = (float)(i + 1);

    SpawnParticle(&g);

    bool pass = true;
    if (g.particles.Count() != 1) pass = false;
    BYTE* p = particles;
    ChanWord* w = (ChanWord*)p;
    for (int i = 0; i < 3; i++)
        if (!Approx(w[P_DW_SCALE + i].f, 1.0f)) pass = false;
    ChanWord* ext = ParticleExt(p, 1);
    if (!Approx(ext[0].f, 1.0f)) pass = false;
    if (!Approx(ext[1].f, 2.0f)) pass = false;
    if (!Approx(ext[2].f, 3.0f)) pass = false;
    if (w[P_DW_GROUP].p != &g) pass = false;
    if (w[P_DW_GROUPID].u != g.id) pass = false;
    if (g.spawnCounter != 1) pass = false;
    // particle[0x00..0x0F] is the group-transform copy.
    for (int i = 0; i < 16; i++)
        if (!Approx(w[0 + i].f, (float)(i + 1))) pass = false;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false; // zero anchor -> pos 0

    return pass;
}

static bool TestSpawnCap()
{
    const int stride = PARTICLE_BASE_BYTES;
    BYTE payload[4] = {0, 0, 0, 0}; // terminator only

    EffectGroup g;
    g.id = 0x55667788u;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;

    // Lazy growth: no storage before the first spawn, then doubling.
    bool pass = (g.particles.Data() == NULL && g.particles.Capacity() == 0);
    for (int i = 0; i < 17; i++) SpawnParticle(&g);
    if (g.particles.Count() != 17) pass = false;
    if (g.particles.Capacity() != 32) pass = false; // 16 -> 32
    if (g.particles.AllocatedBytes() != 32 * stride) pass = false;
    if (g.spawnCounter != 17) pass = false;

    // Hard cap at MAX_GROUP_PARTICLES.
    g.particles.Release();
    g.particles.Reset(stride);
    g.particles.Reserve(MAX_GROUP_PARTICLES);
    g.particles.SetCount(MAX_GROUP_PARTICLES);
    g.spawnCounter = 0;
    SpawnParticle(&g);
    if (g.particles.Count() != MAX_GROUP_PARTICLES) pass = false;
    if (g.spawnCounter != 0) pass = false;
    return pass;
}

static bool TestSpawnKeyframeBind()
{
    static const float kf[] = {0.0f, 0.0f, 1.0f, 1.0f};
    const int ch = 3;
    BYTE payload[32];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x21, ch, 16);
    *(const void**)(payload + 8) = kf;
    // terminator at +16

    const int stride = PARTICLE_BASE_BYTES + 0x40;
    BYTE* particles = NULL;

    EffectGroup g;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x40;
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 2);

    SpawnParticle(&g);

    bool pass = true;
    if (g.particles.Count() != 1) pass = false;
    if (ParticleExt(particles, ch + 1)->p != (const void*)kf) pass = false;
    return pass;
}

static bool TestSpawn0x67()
{
    BYTE table[0x40];
    ZeroMemory(table, sizeof(table));
    *(DWORD*)(table + 4) = 0x3Eu | ((DWORD)(sizeof(table) / 16) << 7); // chunk header: type 0x3E + size
    *(DWORD*)(table + 0x10) = 1;     // point count
    *(float*)(table + 0x20) = 5.0f;  // point 0 x
    *(float*)(table + 0x24) = 0.0f;  // point 0 y
    *(float*)(table + 0x28) = -2.0f; // point 0 z

    BYTE payload[80];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x02, 0, 16); // channel 0 = (1,2,3)
    *(float*)(payload + 4) = 1.0f;
    *(float*)(payload + 8) = 2.0f;
    *(float*)(payload + 12) = 3.0f;
    MakeList2Rec(payload + 16, 0x4F, 0, 16);
    *(BYTE**)(payload + 24) = table;
    MakeList2Rec(payload + 32, 0x67, 0, 4);
    // terminator at +36

    const int stride = PARTICLE_BASE_BYTES + 0x40;
    BYTE* particles = NULL;

    EffectGroup g;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);
    g.pointTable = table;
    g.lifetimeSec = 2.0f;

    SpawnParticle(&g);

    bool pass = (g.particles.Count() == 1);
    ChanWord* w = (ChanWord*)particles;
    // AltanaView 0x67 sets pos = -channel * lifetimeSec * 60.
    if (!Approx(w[P_DW_POS].f, -1.0f * 2.0f * 60.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, -2.0f * 2.0f * 60.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 2].f, -3.0f * 2.0f * 60.0f)) pass = false;
    return pass;
}

// 0x31 adds Rand01()*rec+4 to the channel vector ext[ch..ch+2] (AltanaView
// FUN_0040e650 behavior; see effect_runtime.cpp comment), not to pos.
static bool TestSpawn0x31()
{
    const int ch = 2;
    BYTE payload[32];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x31, ch, 8);
    *(float*)(payload + 4) = 4.0f;

    const int stride = PARTICLE_BASE_BYTES + 0x40;
    BYTE* particles = NULL;

    EffectGroup g;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x40;
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);

    SpawnParticle(&g);

    bool pass = (g.particles.Count() == 1);
    ChanWord* ext = ParticleExt(particles, ch);
    float v = ext[0].f;
    if (v < 0.0f || v > 4.0f) pass = false;
    if (!Approx(ext[1].f, v) || !Approx(ext[2].f, v)) pass = false;
    ChanWord* w = (ChanWord*)particles;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 2].f, 0.0f)) pass = false;
    if (!Approx(ParticleExt(particles, ch + 3)[0].f, 0.0f)) pass = false;
    return pass;
}

// 0x55 maps rec+0x20..0x23 bytes to P_DW_TEXCOLOR[0..3] and rec+4/+8/+12
// floats to P_DW_TEXPARAM[0..2] (AltanaView FUN_0040e650 4-byte mapping).
static bool TestSpawn0x55()
{
    BYTE payload[64];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x55, 0, 0x24);
    *(float*)(payload + 4)  = 1.5f;
    *(float*)(payload + 8)  = 2.5f;
    *(float*)(payload + 12) = 3.5f;
    payload[0x20] = 0x33;
    payload[0x21] = 0x66;
    payload[0x22] = 0x99;
    payload[0x23] = 0xCC;

    const int stride = PARTICLE_BASE_BYTES;
    BYTE* particles = NULL;

    EffectGroup g;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);

    SpawnParticle(&g);

    bool pass = (g.particles.Count() == 1);
    ChanWord* w = (ChanWord*)particles;
    static const BYTE bytes[4] = {0x33, 0x66, 0x99, 0xCC};
    for (int i = 0; i < 4; i++)
        if (!Approx(w[P_DW_TEXCOLOR + i].f, (float)bytes[i] / 255.0f)) pass = false;
    if (!Approx(w[P_DW_TEXPARAM].f, 1.5f)) pass = false;
    if (!Approx(w[P_DW_TEXPARAM + 1].f, 2.5f)) pass = false;
    if (!Approx(w[P_DW_TEXPARAM + 2].f, 3.5f)) pass = false;
    return pass;
}

// AltanaView keeps pos relative to the group anchor (pos starts at zero);
// 0x4F offsets accumulate in pos and 0x08/0x41 normalize that relative pos.
static bool TestSpawnAnchorDirection()
{
    BYTE table[0x40];
    ZeroMemory(table, sizeof(table));
    *(DWORD*)(table + 4) = 0x3Eu | ((DWORD)(sizeof(table) / 16) << 7);
    *(DWORD*)(table + 0x10) = 1;
    *(float*)(table + 0x20) = 0.0f;
    *(float*)(table + 0x24) = 5.0f;
    *(float*)(table + 0x28) = 0.0f;

    BYTE payload[64];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x4F, 0, 16);
    *(BYTE**)(payload + 8) = table;
    MakeList2Rec(payload + 16, 0x08, 2, 8);
    *(float*)(payload + 20) = 3.0f;
    MakeList2Rec(payload + 24, 0x41, 6, 8); // channels 6..8 (no overlap with 2..4)
    *(float*)(payload + 28) = 100.0f;

    const int stride = PARTICLE_BASE_BYTES + 0x40;
    BYTE* particles = NULL;

    EffectGroup g;
    g.anchor[0] = 10.0f;
    g.anchor[1] = -2.0f;
    g.anchor[2] = 3.0f;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x40;
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);
    g.pointTable = table;

    SpawnParticle(&g);

    bool pass = (g.particles.Count() == 1);
    ChanWord* w = (ChanWord*)particles;
    // pos is relative to the anchor: point table (0,5,0); anchor is added
    // only in BuildParticleMatrix.
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 5.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 2].f, 0.0f)) pass = false;
    // direction (0,1,0) * 3
    ChanWord* e08 = ParticleExt(particles, 2);
    if (!Approx(e08[0].f, 0.0f) || !Approx(e08[1].f, 3.0f) || !Approx(e08[2].f, 0.0f)) pass = false;
    // direction (0,1,0) * Rand01()*100
    ChanWord* e41 = ParticleExt(particles, 6);
    if (!Approx(e41[0].f, 0.0f) || !Approx(e41[2].f, 0.0f)) pass = false;
    if (e41[1].f <= 0.0f || e41[1].f > 100.0f) pass = false;
    return pass;
}

// 0x06 sphere offset is centered at the relative origin (anchor is added
// later by the matrix builder).
static bool TestSpawn0x06Anchor()
{
    BYTE payload[32];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x06, 0, 12);
    *(float*)(payload + 4) = 0.0f; // radius random term
    *(float*)(payload + 8) = 2.0f; // base radius

    const int stride = PARTICLE_BASE_BYTES;
    BYTE* particles = NULL;

    EffectGroup g;
    g.anchor[0] = 10.0f;
    g.anchor[1] = -2.0f;
    g.anchor[2] = 3.0f;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);

    SpawnParticle(&g);

    bool pass = (g.particles.Count() == 1);
    ChanWord* w = (ChanWord*)particles;
    float dx = w[P_DW_POS].f;
    float dy = w[P_DW_POS + 1].f;
    float dz = w[P_DW_POS + 2].f;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    if (!Approx(dist, 2.0f)) pass = false;
    return pass;
}

static void CleanupChildTestGroup(EffectGroup* g)
{
    for (size_t i = 0; i < g->children.size(); i++) {
        if (g->children[i]) {
            FreeGroupData(g->children[i]);
            delete g->children[i];
        }
    }
    g->children.clear();
}

// 0x44 copies the parent particle state block (Palladium: particleState +
// hasParticleState + transform mirror); 0x6A/0x53 only initialize transform.
// Parent's dying flag must not be inherited by the child.
static bool TestSpawnChild44And6A()
{
    const DWORD chunkSize = 0x100;
    const DWORD childId = 0x646C6863u; // 'chld'
    BYTE* childChunk = NULL;
    BYTE* dat = MakeDatWithGroupChunk(childId, chunkSize, &childChunk);

    FFXIFile file;
    file.pdat = dat;
    file.dwSize = 16 + chunkSize;

    const int stride = PARTICLE_BASE_BYTES + 0x20;
    BYTE* particles = NULL;

    bool pass = true;
    Effect e;

    // --- 0x44: state copy ---
    {
        BYTE payload[32];
        ZeroMemory(payload, sizeof(payload));
        MakeList2Rec(payload, 0x44, 1, 16);
        *(BYTE**)(payload + 8) = childChunk;

        EffectGroup g;
        g.file = &file;
        g.id = 0x11223344u;
        g.runContext = &e;
        g.dying = true;
        g.list[1] = payload;
        g.payloadCopy = payload;
        g.payloadSize = sizeof(payload);
        g.extraBytes = 0x20;
        g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);
        for (int i = 0; i < 16; i++) g.transform[i] = 100.0f + (float)i;

        SpawnParticle(&g);

        if (g.particles.Count() != 1) pass = false;
        if (g.children.size() != 1) pass = false;
        EffectGroup* child = g.children.size() == 1 ? g.children[0] : NULL;
        if (!child) {
            pass = false;
        } else {
            if (ParticleExt(particles, 1)->p != child) pass = false;
            if (child->dying) pass = false;
            if (child->runContext != &e) pass = false;
            if (!child->hasParticleState) pass = false;
            // SpawnParticle tail-updates the draw matrix (byte 0x40..0x7F)
            // and age/ratio/diff (0xEC..0xFF) after the 0x44 copy.
            if (memcmp(child->particleState, particles, 0x40) != 0) pass = false;
            if (memcmp(child->particleState + 0x80, particles + 0x80,
                       0xEC - 0x80) != 0) pass = false;
            if (memcmp(child->particleState + 0x100, particles + 0x100,
                       8) != 0) pass = false;
            // 0x44 does not call f8b0; the child keeps the loader transform
            // (identity for this synthetic context-free chunk).
            for (int i = 0; i < 16; i++)
                if (!Approx(child->transform[i], (i % 5 == 0) ? 1.0f : 0.0f)) pass = false;
        }
        CleanupChildTestGroup(&g);
    }

    // --- 0x6A: transform only ---
    {
        BYTE payload[32];
        ZeroMemory(payload, sizeof(payload));
        MakeList2Rec(payload, 0x6A, 1, 16);
        *(BYTE**)(payload + 8) = childChunk;

        EffectGroup g;
        g.file = &file;
        g.id = 0x22334455u;
        g.runContext = &e;
        g.dying = true;
        g.list[1] = payload;
        g.payloadCopy = payload;
        g.payloadSize = sizeof(payload);
        g.extraBytes = 0x20;
        g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);
        g.groupFlags = 0x80u; // skip the camera-basis branch in this unit test
        for (int i = 0; i < 4; i++) g.transform[i * 5] = 1.0f;
        g.transform[12] = 212.0f; g.transform[13] = 213.0f; g.transform[14] = 214.0f;

        SpawnParticle(&g);

        if (g.particles.Count() != 1) pass = false;
        if (g.children.size() != 1) pass = false;
        EffectGroup* child = g.children.size() == 1 ? g.children[0] : NULL;
        if (!child) {
            pass = false;
        } else {
            if (ParticleExt(particles, 1)->p != child) pass = false;
            if (child->dying) pass = false;
            if (child->runContext != &e) pass = false;
            if (child->hasParticleState) pass = false;
            // 0x6A: f8b0(anchor+pos=0, particle[0x00..0x0F]=g.transform)
            // yields identity linear and g.transform translation 212..214.
            for (int i = 0; i < 16; i++) {
                float want = (i % 5 == 0) ? 1.0f : 0.0f;
                if (i >= 12 && i <= 14) want = g.transform[i];
                if (!Approx(child->transform[i], want)) pass = false;
            }
        }
        CleanupChildTestGroup(&g);
    }

    file.pdat = NULL;
    file.dwSize = 0;
    delete[] dat;
    return pass;
}

// An out-of-range channel skips 0x44/0x53/0x6A child creation entirely.
static bool TestSpawnChildInvalidChannel()
{
    const DWORD chunkSize = 0x100;
    const DWORD childId = 0x646C6863u;
    BYTE* childChunk = NULL;
    BYTE* dat = MakeDatWithGroupChunk(childId, chunkSize, &childChunk);

    FFXIFile file;
    file.pdat = dat;
    file.dwSize = 16 + chunkSize;

    BYTE payload[32];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x6A, 0x100, 16);
    *(BYTE**)(payload + 8) = childChunk;

    const int stride = PARTICLE_BASE_BYTES + 0x20;
    BYTE* particles = NULL;

    EffectGroup g;
    g.file = &file;
    g.id = 1;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x20;
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);

    SpawnParticle(&g);

    bool pass = (g.particles.Count() == 1 && g.children.empty());
    file.pdat = NULL;
    file.dwSize = 0;
    delete[] dat;
    return pass;
}

// 0x4F must clamp its point count to what fits inside the point-table chunk.
static bool TestSpawn4FClamped()
{
    BYTE table[0x40];
    ZeroMemory(table, sizeof(table));
    // declared chunk size 0x20: no room for a point at +0x20
    *(DWORD*)(table + 4) = 0x3Eu | ((DWORD)(0x20 / 16) << 7);
    *(DWORD*)(table + 0x10) = 5; // claims 5 points
    *(float*)(table + 0x20) = 7.0f;
    *(float*)(table + 0x24) = 8.0f;
    *(float*)(table + 0x28) = 9.0f;

    BYTE payload[32];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x4F, 0, 16);
    *(BYTE**)(payload + 8) = table;

    const int stride = PARTICLE_BASE_BYTES;
    BYTE* particles = NULL;

    EffectGroup g;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);
    g.pointTable = table;

    SpawnParticle(&g);

    bool pass = (g.particles.Count() == 1);
    ChanWord* w = (ChanWord*)particles;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 2].f, 0.0f)) pass = false;
    return pass;
}

// -----------------------------------------------------------------------------
// Task 5: ParticleFrameUpdate (list3 per-frame channel updates)
// -----------------------------------------------------------------------------
// Initialize a hand-built group whose list3 points at `payload` and whose
// particle matrix inherits an identity group transform.
static BYTE* InitUpdateGroup(EffectGroup& g, BYTE* payload, int payloadSize,
                             int extraBytes, int stride)
{
    g.list[2] = payload;
    g.payloadCopy = payload;
    g.payloadSize = payloadSize;
    g.extraBytes = extraBytes;
    BYTE* particles = InitTestParticles(g, stride, 1);
    for (int i = 0; i < 4; i++) g.transform[i * 5] = 1.0f;
    return particles;
}

// 0x02/0x05/0x08 add channel vector * (dt*60) (AltanaView frame delta) to
// pos/rot/scale; with dt=1/60 the channel is applied once per call. The
// matrix is rebuilt from the resulting pos/rot/scale.
static bool TestUpdateList3Vector()
{
    BYTE payload[16];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x02, 2, 4);
    MakeList2Rec(payload + 4, 0x05, 2, 4);
    MakeList2Rec(payload + 8, 0x08, 2, 4);
    // terminator at +12

    const int stride = PARTICLE_BASE_BYTES + 0x20;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0x20, stride);
    g.lifetimeSec = 1.0f;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_SCALE].f = 1.0f;
    w[P_DW_SCALE + 1].f = 1.0f;
    w[P_DW_SCALE + 2].f = 1.0f;
    ChanWord* ext = ParticleExt(particles, 2);
    ext[0].f = 1.5f;
    ext[1].f = 0.0f;
    ext[2].f = 0.0f;

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);

    bool pass = true;
    const float inc = 1.5f; // 1.5 * (1/60 * 60)
    if (!Approx(w[P_DW_POS].f, inc)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_ROT].f, inc)) pass = false;
    if (!Approx(w[P_DW_ROT + 1].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_SCALE].f, 1.0f + inc)) pass = false;
    if (!Approx(w[P_DW_SCALE + 1].f, 1.0f)) pass = false;
    // the channel vector itself is only integrated into pos/rot/scale
    if (!Approx(ext[0].f, 1.5f)) pass = false;
    // FUN_0040e300 builds the draw matrix from pos/rot/scale at draw time.
    BuildParticleMatrix(&g, particles, (g.groupFlags & 1u) != 0, true);
    if (!Approx(w[P_DW_MATRIX + 12].f, inc)) pass = false;
    if (!Approx(w[P_DW_MATRIX + 15].f, 1.0f)) pass = false;
    return pass;
}

// 0x0F-0x21 evaluate the keyframe cursor at ext[ch+1], write the result to
// DWORD field type+0x11 and use factor pi for 0x12-0x14 (rotation).
static bool TestUpdateKeyframeField()
{
    static const float kf[] = {0.0f, 0.0f, 0.5f, 10.0f, 1.0f, 20.0f};
    BYTE payload[12];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x0F, 3, 4);
    MakeList2Rec(payload + 4, 0x12, 3, 4);
    // terminator at +8

    const int stride = PARTICLE_BASE_BYTES + 0x20;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0x20, stride);
    g.lifetimeSec = 2.0f;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_AGE].f = 1.0f;
    w[P_DW_RATIO].f = 0.5f;
    // At ratio 0.5 the first key (0.5, 10) is already reached (rotation
    // channels store factor*value = 10*pi).
    w[P_DW_POS].f = 10.0f;
    w[P_DW_ROT].f = 10.0f * 3.14159265f;
    ParticleExt(particles, 4)->p = kf; // cursor at ext[ch+1], ch = 3

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);

    // new ratio = (1 + 1/60) / 2 = 0.508333; linear on [(0.5,10),(1,20)]
    const float expected = 10.0f + ((1.0f / 60.0f) / 2.0f) / 0.5f * 10.0f;
    const float pi = 3.14159265f;
    bool pass = true;
    if (!Approx(w[P_DW_POS].f, expected)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 0.0f)) pass = false;   // not 0x10
    if (!Approx(w[P_DW_ROT].f, expected * pi)) pass = false; // 0x12 factor pi
    if (!Approx(w[P_DW_ROT + 1].f, 0.0f)) pass = false;  // not 0x13
    if (ParticleExt(particles, 4)->p != kf + 2) pass = false; // cursor advanced
    return pass;
}

// 0x27/0x28 add rec+4*(dt*60) to P_DW_UV U/V (with dt=1/60 the record value
// is applied once); 0x2C scales the channel vector by recValue^(dt*60).
static bool TestUpdateUvExp()
{
    BYTE payload[28];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x27, 0, 8);
    *(float*)(payload + 4) = 0.5f;
    MakeList2Rec(payload + 8, 0x28, 0, 8);
    *(float*)(payload + 12) = 0.25f;
    MakeList2Rec(payload + 16, 0x2C, 1, 8);
    *(float*)(payload + 20) = 2.0f;
    // terminator at +24

    const int stride = PARTICLE_BASE_BYTES + 0x20;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0x20, stride);
    g.lifetimeSec = 1.0f;

    ChanWord* w = (ChanWord*)particles;
    ChanWord* ext = ParticleExt(particles, 1);
    ext[0].f = 3.0f;
    ext[1].f = 4.0f;
    ext[2].f = 5.0f;

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);

    bool pass = true;
    if (!Approx(w[P_DW_UV].f, 0.5f)) pass = false;
    if (!Approx(w[P_DW_UV + 1].f, 0.25f)) pass = false;
    // dt*60 = 1 -> factor 2^1 = 2
    if (!Approx(ext[0].f, 6.0f)) pass = false;
    if (!Approx(ext[1].f, 8.0f)) pass = false;
    if (!Approx(ext[2].f, 10.0f)) pass = false;
    if (!Approx(ParticleExt(particles, 0)[0].f, 0.0f)) pass = false;
    return pass;
}

// age += dt; ratio = clamp(age / lifetimeSec, 0, 1); lifetimeSec <= 0 yields
// ratio 0.0 (AltanaView branch) without dividing by zero.
static bool TestUpdateLifetime()
{
    BYTE payload[4];
    ZeroMemory(payload, sizeof(payload)); // terminator only
    const int stride = PARTICLE_BASE_BYTES;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0, stride);
    g.lifetimeSec = 2.0f;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_AGE].f = 0.5f;
    ParticleFrameUpdate(&g, particles, 0.25f);

    bool pass = true;
    if (!Approx(w[P_DW_AGE].f, 0.75f)) pass = false;
    if (!Approx(w[P_DW_RATIO].f, 0.375f)) pass = false;

    w[P_DW_AGE].f = 1.9f;
    w[P_DW_RATIO].f = 0.95f;
    ParticleFrameUpdate(&g, particles, 0.5f);
    if (!Approx(w[P_DW_AGE].f, 2.4f)) pass = false;
    if (!Approx(w[P_DW_RATIO].f, 1.0f)) pass = false; // clamped

    g.lifetimeSec = 0.0f;
    w[P_DW_AGE].f = 0.0f;
    w[P_DW_RATIO].f = 0.0f;
    ParticleFrameUpdate(&g, particles, 0.1f);
    if (!Approx(w[P_DW_AGE].f, 0.1f)) pass = false;
    if (!Approx(w[P_DW_RATIO].f, 0.0f)) pass = false;
    return pass;
}

// On the frame where age crosses lifetime, integration dt is clamped to the
// remaining lifetime (lifetime - oldAge); once already at/over lifetime at
// entry, list3 integration is skipped (effective dt = 0) while age still
// advances.
static bool TestUpdateExpiryDt()
{
    BYTE payload[24];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x02, 2, 4);   // pos += ext[2] * fdt
    MakeList2Rec(payload + 4, 0x03, 4, 16); // channel[4] += rec * fdt
    *(float*)(payload + 8) = 60.0f;
    *(float*)(payload + 12) = 0.0f;
    *(float*)(payload + 16) = 0.0f;
    // terminator at +20

    const int stride = PARTICLE_BASE_BYTES + 0x40;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0x40, stride);
    g.lifetimeSec = 1.0f;

    ChanWord* w = (ChanWord*)particles;
    ChanWord* ext2 = ParticleExt(particles, 2);
    ext2[0].f = 1.0f;
    ext2[1].f = 0.0f;
    ext2[2].f = 0.0f;
    ChanWord* ext4 = ParticleExt(particles, 4);
    w[P_DW_AGE].f = 0.9f;
    w[P_DW_RATIO].f = 0.9f;

    // crossing frame: oldAge 0.9, age 1.1, remaining dt = 0.1 -> fdt = 6
    ParticleFrameUpdate(&g, particles, 0.2f);
    bool pass = true;
    if (!Approx(w[P_DW_AGE].f, 1.1f)) pass = false;
    if (!Approx(w[P_DW_RATIO].f, 1.0f)) pass = false;
    if (!Approx(w[P_DW_POS].f, 6.0f)) pass = false;
    if (!Approx(ext4[0].f, 360.0f)) pass = false;

    // already expired at entry (age == lifetime): no integration
    w[P_DW_POS].f = 0.0f;
    w[P_DW_AGE].f = 1.0f;
    w[P_DW_RATIO].f = 1.0f;
    ext4[0].f = 0.0f;
    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);
    if (!Approx(w[P_DW_AGE].f, 1.0f + 1.0f / 60.0f)) pass = false;
    if (!Approx(w[P_DW_RATIO].f, 1.0f)) pass = false;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false;
    if (!Approx(ext4[0].f, 0.0f)) pass = false;

    // already expired at entry (age > lifetime): still no integration
    w[P_DW_AGE].f = 1.5f;
    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);
    if (!Approx(w[P_DW_AGE].f, 1.5f + 1.0f / 60.0f)) pass = false;
    if (!Approx(w[P_DW_RATIO].f, 1.0f)) pass = false;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false;
    if (!Approx(ext4[0].f, 0.0f)) pass = false;
    return pass;
}

// 0x03/0x06/0x09 add rec+4/+8/+12 * (dt*60) to the channel vector (with
// dt=1/60 the record values are applied once).
static bool TestUpdateList3Accel()
{
    BYTE payload[52];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x03, 0, 16);
    *(float*)(payload + 4) = 60.0f;
    *(float*)(payload + 8) = 120.0f;
    *(float*)(payload + 12) = -60.0f;
    MakeList2Rec(payload + 16, 0x06, 4, 16);
    *(float*)(payload + 20) = 60.0f;
    *(float*)(payload + 24) = 120.0f;
    *(float*)(payload + 28) = -60.0f;
    MakeList2Rec(payload + 32, 0x09, 8, 16);
    *(float*)(payload + 36) = 60.0f;
    *(float*)(payload + 40) = 120.0f;
    *(float*)(payload + 44) = -60.0f;
    // terminator at +48

    const int stride = PARTICLE_BASE_BYTES + 0x40;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0x40, stride);
    g.lifetimeSec = 1.0f;

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);

    bool pass = true;
    const int chans[3] = {0, 4, 8};
    for (int c = 0; c < 3; c++) {
        ChanWord* ext = ParticleExt(particles, chans[c]);
        if (!Approx(ext[0].f, 60.0f)) pass = false;
        if (!Approx(ext[1].f, 120.0f)) pass = false;
        if (!Approx(ext[2].f, -60.0f)) pass = false;
    }
    ChanWord* w = (ChanWord*)particles;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false; // accel does not move pos directly
    return pass;
}

// 0x35-0x37 evaluate keyframes into P_DW_TEXPARAM[0..2] (field type+2).
static bool TestUpdateTexParamKeyframe()
{
    static const float kf[] = {0.0f, 0.0f, 1.0f, 1.0f};
    BYTE payload[16];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x35, 5, 4);
    MakeList2Rec(payload + 4, 0x36, 5, 4);
    MakeList2Rec(payload + 8, 0x37, 5, 4);
    // terminator at +12

    const int stride = PARTICLE_BASE_BYTES + 0x20;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0x20, stride);
    g.lifetimeSec = 2.0f;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_AGE].f = 1.0f;
    w[P_DW_RATIO].f = 0.5f;
    for (int i = 0; i < 3; i++) w[P_DW_TEXPARAM + i].f = 0.5f;
    ParticleExt(particles, 6)->p = kf; // cursor at ext[ch+1], ch = 5

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);

    const float expected = (1.0f + 1.0f / 60.0f) / 2.0f;
    bool pass = true;
    for (int i = 0; i < 3; i++)
        if (!Approx(w[P_DW_TEXPARAM + i].f, expected)) pass = false;
    if (!Approx(w[P_DW_TEXCOLOR].f, 0.0f)) pass = false;
    return pass;
}

// 0x25 copies the particle state to the channel's child group; 0x33/0x46
// synchronize the child transform when the channel pointer is in children[].
static bool TestUpdateChildLinks()
{
    BYTE payload[16];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x33, 3, 4);
    MakeList2Rec(payload + 4, 0x25, 1, 4);
    MakeList2Rec(payload + 8, 0x46, 4, 4);
    // terminator at +12

    const int stride = PARTICLE_BASE_BYTES + 0x20;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0x20, stride);
    g.lifetimeSec = 1.0f;
    g.groupFlags = 0x00800000u; // particle-only matrix

    EffectGroup child, other;
    g.children.push_back(&child);

    ChanWord* w = (ChanWord*)particles;
    // 0x800000 suppresses the per-frame group copy; the input particle
    // matrix is particle[0x00..0x0F]. The draw matrix starts at the same
    // value the final frame update will write, so the 0x25 state copy can be
    // compared byte-for-byte after the update.
    for (int i = 0; i < 4; i++) {
        w[0 + i * 5].f = 1.0f;
        w[P_DW_MATRIX + i * 5].f = 1.0f;
    }
    w[P_DW_MATRIX + 12].f = 5.0f;
    w[P_DW_POS].f = 5.0f;
    w[P_DW_SCALE].f = 1.0f;
    w[P_DW_SCALE + 1].f = 1.0f;
    w[P_DW_SCALE + 2].f = 1.0f;
    ParticleExt(particles, 1)->p = &child;
    ParticleExt(particles, 3)->p = &child;
    ParticleExt(particles, 4)->p = &other;

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);

    bool pass = true;
    // 0x25 copies the particle fixed state before age/ratio and the draw
    // matrix are finalized; compare stable bytes and the matrix with tolerance.
    if (memcmp(child.particleState, particles, 0x40) != 0) pass = false;
    if (!Approx(((float*)child.particleState)[P_DW_AGE], 0.0f)) pass = false;
    if (!Approx(((float*)child.particleState)[P_DW_RATIO], 0.0f)) pass = false;
    for (int i = 0; i < 16; i++) {
        float a = ((float*)child.particleState)[P_DW_MATRIX + i];
        float b = w[P_DW_MATRIX + i].f;
        if (!Approx(a, b)) pass = false;
    }
    if (memcmp(child.particleState + 0x80, particles + 0x80,
               0xEC - 0x80) != 0) pass = false;
    if (memcmp(child.particleState + 0x100, particles + 0x100, 8) != 0) pass = false;
    if (!child.hasParticleState) pass = false;
    // particle matrix translation x == pos.x
    if (!Approx(child.transform[12], 5.0f)) pass = false;
    if (!Approx(child.transform[13], 0.0f)) pass = false;
    if (!Approx(child.transform[14], 0.0f)) pass = false;
    if (!Approx(child.transform[15], 1.0f)) pass = false;
    // a pointer that is not one of g.children is ignored
    for (int i = 0; i < 16; i++)
        if (other.transform[i] != 0.0f) pass = false;
    if (other.hasParticleState) pass = false;
    return pass;
}

// BuildParticleMatrix prepends g->transform (AltanaView group transform
// hierarchy; the legacy 0x00800000 skip was removed).
static bool TestUpdateMatrixInherit()
{
    BYTE payload[4];
    ZeroMemory(payload, sizeof(payload)); // terminator only
    const int stride = PARTICLE_BASE_BYTES;
    EffectGroup g;
    BYTE* particles = InitUpdateGroup(g, payload, sizeof(payload), 0, stride);
    g.lifetimeSec = 1.0f;
    // group transform: translation (10,0,0)
    ZeroMemory(g.transform, sizeof(g.transform));
    g.transform[0] = g.transform[5] = g.transform[10] = g.transform[15] = 1.0f;
    g.transform[12] = 10.0f;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_POS].f = 5.0f;
    w[P_DW_SCALE].f = 1.0f;
    w[P_DW_SCALE + 1].f = 1.0f;
    w[P_DW_SCALE + 2].f = 1.0f;

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);
    bool pass = true;
    if (!Approx(w[0 + 12].f, 10.0f)) pass = false;
    BuildParticleMatrix(&g, particles, false, false);
    if (!Approx(w[P_DW_MATRIX + 12].f, 15.0f)) pass = false;

    // 0x800000 suppresses the per-frame group copy. The input matrix
    // particle[0x00..0x0F] still holds the group transform from the first
    // call, so the draw-time result remains 15.
    g.groupFlags = 0x00800000u;
    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);
    if (!Approx(w[0 + 12].f, 10.0f)) pass = false;
    BuildParticleMatrix(&g, particles, false, false);
    if (!Approx(w[P_DW_MATRIX + 12].f, 15.0f)) pass = false;
    return pass;
}

// -----------------------------------------------------------------------------
// Task 6: GroupUpdate, child lifecycle, timeline helpers
// -----------------------------------------------------------------------------
// Timeline records: rec[0] = op, rec[1] = record length in DWORDs (signed
// byte), rec+4 = u16 delta frames, rec+6 = u16 arg, rec+8 = id.
static bool TestTimelineSkip()
{
    BYTE buf[64];
    ZeroMemory(buf, sizeof(buf));
    BYTE* r3d = buf;              // 0x3D '=' block start (12 bytes)
    r3d[0] = 0x3D; r3d[1] = 3; *(WORD*)(r3d + 4) = 5;
    BYTE* rBody = buf + 12;       // 0x01 filler inside block (8 bytes)
    rBody[0] = 0x01; rBody[1] = 2; *(WORD*)(rBody + 4) = 7;
    BYTE* r3e = buf + 20;         // 0x3E block end (12 bytes)
    r3e[0] = 0x3E; r3e[1] = 3; *(WORD*)(r3e + 4) = 11;
    BYTE* r2 = buf + 32;          // 0x02 create group (12 bytes)
    r2[0] = 0x02; r2[1] = 3; *(WORD*)(r2 + 4) = 13; *(WORD*)(r2 + 6) = 60;
    *(DWORD*)(r2 + 8) = 0x31707267u;
    BYTE* r69 = buf + 44;         // 0x69 'i' end (12 bytes)
    r69[0] = 0x69; r69[1] = 3; *(WORD*)(r69 + 4) = 17;
    BYTE* rEnd = buf + 56;        // terminator op 0
    rEnd[0] = 0;

    BYTE one[128];
    ZeroMemory(one, sizeof(one));
    one[0] = 0x02; one[1] = 0x1F; // 31 DWORDs -> 124 bytes
    if (TimelineNext(one) != one + 124) return false;
    if (TimelineNext(r3d) != rBody) return false;
    if (TimelineNext(rBody) != r3e) return false;
    if (TimelineNext(r3e) != r2) return false;
    if (TimelineNext(r2) != r69) return false;
    if (TimelineNext(r69) != rEnd) return false;
    if (TimelineNext(rEnd) != rEnd) return false;

    // skip starts at 0x3D, passes the block body and the 0x3E marker and
    // returns the record after 0x3E
    if (TimelineSkipToAfter(r3d, 0x3E) != r2) return false;
    // same result when starting right after 0x3D
    if (TimelineSkipToAfter(rBody, 0x3E) != r2) return false;
    // current record matches op -> next record
    if (TimelineSkipToAfter(r2, 0x02) != r69) return false;
    // op not present -> stops at the terminator
    if (TimelineSkipToAfter(r3d, 0x55) != rEnd) return false;
    if (TimelineSkipToAfter(rEnd, 0x3E) != rEnd) return false;

    if (TimelineSkipToEnd(r3d) != rEnd) return false;
    if (TimelineSkipToEnd(r2) != rEnd) return false;
    if (TimelineSkipToEnd(rEnd) != rEnd) return false;
    if (*TimelineSkipToEnd(r69) != 0) return false;
    return true;
}

static bool TestGroupSpawnAndLifetime()
{
    const float dt = 1.0f / 60.0f;
    BYTE list2[4] = {0, 0, 0, 0};
    const int stride = PARTICLE_BASE_BYTES;

    EffectGroup g;
    g.list[1] = list2;
    g.payloadCopy = list2;
    g.payloadSize = sizeof(list2);
    g.durationSec = 3.0f / 60.0f;
    g.spawnTimerSec = g.durationSec;
    g.spawnNextSec = g.durationSec;
    g.spawnPeriodSec = 1.0f / 60.0f;
    g.spawnCount = 2;
    // spawnBatchCount is left 0: GroupUpdate falls back to spawnCount
    g.lifetimeSec = 1.0f / 60.0f;
    g.extraBytes = 0;
    g.particleStride = stride;
    BYTE* particles = InitTestParticles(g, stride, 4);

    bool pass = true;
    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 1.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 2) pass = false;
    if (g.particles.Count() != 2) pass = false;
    if (g.dying) pass = false;

    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 2.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 4) pass = false;
    if (g.particles.Count() != 2) pass = false;
    if (g.dying) pass = false;

    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 3.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 6) pass = false;
    if (g.particles.Count() != 2) pass = false;
    if (g.dying) pass = false;

    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 4.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 6) pass = false;
    if (g.particles.Count() != 0) pass = false;
    if (!g.dying) pass = false;

    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 5.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 6) pass = false;
    if (!g.dying) pass = false;
    if (g.particles.Count() != 0) pass = false;
    if (g.particles.Capacity() != 4 ||
        g.particles.AllocatedBytes() != 4 * stride) pass = false;
    if (g.spawnBatchCount != 2) pass = false;
    for (int i = 0; i < 4 * stride; i++)
        if (particles[i] != 0) { pass = false; break; }
    return pass;
}

static bool TestChildLimits()
{
    BYTE dummy[16];
    ZeroMemory(dummy, sizeof(dummy));

    EffectGroup parent;
    parent.chunk = dummy;
    parent.depth = 8;
    if (CreateChildGroupFromChunk(&parent, dummy, 1.0f, false) != NULL) return false;
    if (!parent.children.empty()) return false;

    parent.chunk = dummy;
    parent.depth = 0;
    parent.children.resize(MAX_EFFECT_CHILDREN, NULL);
    if (CreateChildGroupFromChunk(&parent, dummy, 1.0f, false) != NULL) return false;
    if (parent.children.size() != MAX_EFFECT_CHILDREN) return false;
    return true;
}

static bool TestChildCleanup()
{
    const float dt = 1.0f / 60.0f;
    const int stride = PARTICLE_BASE_BYTES + 0x20;
    BYTE* particles = NULL;

    EffectGroup* child = new EffectGroup();
    child->dying = true;
    child->particles.SetCount(0);
    child->durationSec = 10.0f;
    child->lifetimeSec = 10.0f;

    BYTE list2[32];
    ZeroMemory(list2, sizeof(list2));
    MakeList2Rec(list2, 0x3C, 0, 16);
    *(EffectGroup**)(list2 + 8) = child;

    EffectGroup g;
    g.list[1] = list2;
    g.payloadCopy = list2;
    g.payloadSize = sizeof(list2);
    g.extraBytes = 0x20;
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);
    g.particles.SetCount(1);
    g.lifetimeSec = 10.0f;
    g.durationSec = 10.0f;
    g.dying = true; // skip spawning; keep the hand-placed particle
    g.spawnNextSec = -1.0f;
    g.children.push_back(child);

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_SCALE].f = w[P_DW_SCALE + 1].f = w[P_DW_SCALE + 2].f = 1.0f;
    ChanWord* ext = ParticleExt(particles, 0);
    ext[0].p = child;
    ext[3].p = &g; // sentinel pointer that must not be cleared
    ext[5].p = child;

    GroupUpdate(&g, dt);

    bool pass = true;
    if (!g.children.empty()) pass = false;
    if (g.particles.Count() != 1) pass = false;
    if (ext[0].p != NULL) pass = false;
    if (ext[3].p != &g) pass = false;
    if (ext[5].p != NULL) pass = false;
    if (*(EffectGroup**)(list2 + 8) != NULL) pass = false;
    return pass;
}

// list2 0x3C: after copying the parent particle state to the child group the
// child's spawn batch runs and each spawned particle receives a frame update
// (AltanaView FUN_0040e600 / FUN_0040e650 tail).
static bool TestSpawn0x3CChildUpdate()
{
    EffectGroup child;
    const int stride = PARTICLE_BASE_BYTES;
    InitTestParticles(child, stride, 4);
    BYTE childList2[4] = {0, 0, 0, 0};
    child.list[1] = childList2;
    child.payloadCopy = childList2;
    child.payloadSize = sizeof(childList2);
    child.spawnCount = 2;
    child.lifetimeSec = 1.0f;
    child.durationSec = 1.0f;

    BYTE parentList2[32];
    ZeroMemory(parentList2, sizeof(parentList2));
    MakeList2Rec(parentList2, 0x3C, 0, 16);
    *(EffectGroup**)(parentList2 + 8) = &child;

    EffectGroup g;
    g.id = 0x11223344u;
    g.list[1] = parentList2;
    g.payloadCopy = parentList2;
    g.payloadSize = sizeof(parentList2);
    g.particleStride = stride;
    BYTE* pparticles = InitTestParticles(g, stride, 1);
    g.lifetimeSec = 1.0f;
    g.durationSec = 1.0f;
    g.transform[0] = g.transform[5] = g.transform[10] = g.transform[15] = 1.0f;
    g.transform[12] = 7.0f; // parent translation x=7

    SpawnParticle(&g);

    bool pass = true;
    if (g.particles.Count() != 1) pass = false;
    if (!child.hasParticleState) pass = false;
    // The parent particle receives its tail update after 0x3C copied state.
    if (memcmp(child.particleState, pparticles, 0x40) != 0) pass = false;
    if (memcmp(child.particleState + 0x80, pparticles + 0x80,
               0xEC - 0x80) != 0) pass = false;
    if (memcmp(child.particleState + 0x100, pparticles + 0x100, 8) != 0) pass = false;
    if (child.particles.Count() != 2) pass = false;
    if (child.spawnCounter != 2) pass = false;
    if (!Approx(child.transform[12], 7.0f)) pass = false;
    for (int i = 0; i < child.particles.Count(); i++) {
        BYTE* cp = child.particles.At(i);
        ChanWord* cw = (ChanWord*)cp;
        if (cw[P_DW_GROUP].p != &child) pass = false;
        if (!Approx(cw[P_DW_AGE].f, 1.0f / 60.0f)) pass = false;
        if (!Approx(cw[0 + 12].f, 7.0f)) pass = false;
        BuildParticleMatrix(&child, cp, false, true);
        if (!Approx(cw[P_DW_MATRIX + 12].f, 7.0f)) pass = false;
    }
    return pass;
}

// Group transform initialization: identity default for groups without a
// parent transform; list1 type 0x11 with rec+4 != 0 resets to identity;
// rec+4 == 0 leaves the transform alone; parent-initialized children skip it.
static bool TestGroupUpdateTransformInit()
{
    const float dt = 1.0f / 60.0f;
    bool pass = true;

    // A: no list1 records, zero transform -> identity default
    {
        BYTE list1[4] = {0, 0, 0, 0};
        EffectGroup g;
        g.list[0] = list1;
        g.payloadCopy = list1;
        g.payloadSize = sizeof(list1);
        g.dying = true;
        g.durationSec = 1.0f;
        g.lifetimeSec = 1.0f;
        GroupUpdate(&g, dt);
        for (int i = 0; i < 16; i++)
            if (!Approx(g.transform[i], (i % 5 == 0) ? 1.0f : 0.0f)) pass = false;
    }

    // B: list1 type 0x11 rec+4 != 0 resets a non-zero transform to identity
    {
        BYTE list1[16];
        ZeroMemory(list1, sizeof(list1));
        MakeList2Rec(list1, 0x11, 0, 8);
        *(DWORD*)(list1 + 4) = 2;
        EffectGroup g;
        g.list[0] = list1;
        g.payloadCopy = list1;
        g.payloadSize = sizeof(list1);
        g.dying = true;
        g.durationSec = 1.0f;
        g.lifetimeSec = 1.0f;
        for (int i = 0; i < 4; i++) g.transform[i * 5] = 1.0f;
        g.transform[12] = 5.0f;
        GroupUpdate(&g, dt);
        for (int i = 0; i < 16; i++)
            if (!Approx(g.transform[i], (i % 5 == 0) ? 1.0f : 0.0f)) pass = false;
    }

    // C: list1 type 0x11 rec+4 == 0 keeps the existing transform
    {
        BYTE list1[16];
        ZeroMemory(list1, sizeof(list1));
        MakeList2Rec(list1, 0x11, 0, 8);
        *(DWORD*)(list1 + 4) = 0;
        EffectGroup g;
        g.list[0] = list1;
        g.payloadCopy = list1;
        g.payloadSize = sizeof(list1);
        g.dying = true;
        g.durationSec = 1.0f;
        g.lifetimeSec = 1.0f;
        for (int i = 0; i < 4; i++) g.transform[i * 5] = 1.0f;
        g.transform[12] = 5.0f;
        GroupUpdate(&g, dt);
        if (!Approx(g.transform[12], 5.0f)) pass = false;
        if (!Approx(g.transform[0], 1.0f)) pass = false;
    }

    // D: parent-initialized transform ignores the type 0x11 reset
    {
        BYTE list1[16];
        ZeroMemory(list1, sizeof(list1));
        MakeList2Rec(list1, 0x11, 0, 8);
        *(DWORD*)(list1 + 4) = 3;
        EffectGroup child;
        child.list[0] = list1;
        child.payloadCopy = list1;
        child.payloadSize = sizeof(list1);
        child.dying = true;
        child.durationSec = 1.0f;
        child.lifetimeSec = 1.0f;
        float parentM[16];
        ZeroMemory(parentM, sizeof(parentM));
        parentM[0] = parentM[5] = parentM[10] = parentM[15] = 1.0f;
        parentM[12] = 9.0f;
        SyncChildTransform(&child, parentM);
        GroupUpdate(&child, dt);
        if (!Approx(child.transform[12], 9.0f)) pass = false;
        if (!Approx(child.transform[0], 1.0f)) pass = false;
    }
    return pass;
}

// UpdateEffectFrame timeline: 0x02 creates a group with catch-up update,
// 0x3D skips through the next 0x3E (ignoring its delta), 0x69 jumps to the
// terminator, and groups receive one 1/60s update per call.
static bool TestUpdateEffectFrameTimeline()
{
    const DWORD chunkSize = 0x100;
    const DWORD id = 0x31707267u; // 'grp1'
    BYTE* chunk = NULL;
    BYTE* dat = MakeDatWithGroupChunk(id, chunkSize, &chunk);
    *(WORD*)(chunk + 0x76) = 59;   // spawnPeriod = 60/60 = 1.0s
    chunk[0x78] = 0;               // spawnCount = 1
    chunk[0x79] = 0;
    *(DWORD*)(chunk + 0x80) = 0x90;  // list1 terminator (zeroed payload start)
    *(DWORD*)(chunk + 0x84) = 0x94;  // list2 type 1 record
    *(DWORD*)(chunk + 0x88) = 0xBC;  // list3 terminator
    *(DWORD*)(chunk + 0x8C) = 0xC0;  // list4 terminator
    BYTE* rec = chunk + 0x94;
    rec[0] = 1;
    rec[1] = 9;                        // 36 bytes
    memcpy(rec + 0x0C, "nulp", 4);
    rec[0x20] = 0;                     // extraBytes
    rec[0x21] = 0x57;                  // kind nulp (no element)
    *(WORD*)(rec + 0x22) = 120;        // lifetime 2.0s

    FFXIFile file;
    file.pdat = dat;
    file.dwSize = 16 + chunkSize;

    BYTE timeline[64];
    ZeroMemory(timeline, sizeof(timeline));
    BYTE* r0 = timeline;        // 0x02 create group, duration 60 frames
    r0[0] = 0x02; r0[1] = 3; *(WORD*)(r0 + 4) = 0; *(WORD*)(r0 + 6) = 60;
    *(DWORD*)(r0 + 8) = id;
    BYTE* r1 = timeline + 12;   // 0x3D skip block, delta 5
    r1[0] = 0x3D; r1[1] = 3; *(WORD*)(r1 + 4) = 5;
    BYTE* r2 = timeline + 24;   // filler inside block, delta 7
    r2[0] = 0x01; r2[1] = 2; *(WORD*)(r2 + 4) = 7;
    BYTE* r3 = timeline + 32;   // block end marker, delta 11
    r3[0] = 0x3E; r3[1] = 3; *(WORD*)(r3 + 4) = 11;
    BYTE* r4 = timeline + 44;   // 0x69 end, delta 100
    r4[0] = 0x69; r4[1] = 3; *(WORD*)(r4 + 4) = 100;
    BYTE* r5 = timeline + 56;   // terminator
    r5[0] = 0;

    Effect e;
    e.mainChunk = chunk;
    e.timeline = timeline;
    e.eventTime = 0;
    e.frame = 10;
    e.file = &file;
    // remainingTime model: dt=1/60 then the group catch-up is 7/60.
    e.remainingTime = -6.0f / 60.0f;

    BOOL ok = UpdateEffectFrame(&e);

    bool pass = true;
    if (ok != TRUE) pass = false;
    if ((int)e.groups.size() != 1) pass = false;
    EffectGroup* g = (int)e.groups.size() == 1 ? e.groups[0] : NULL;
    if (!g) {
        pass = false;
    } else {
        if (g->spawnCounter != 1) pass = false;
        if (g->particles.Count() != 1) pass = false;
        if (g->dying) pass = false;
        // one catch-up update 7/60; no second update on the creation frame
        if (!Approx(g->frameAccum, 7.0f / 60.0f)) pass = false;
    }
    // 0 + delta(0x3D)=5 + delta(0x69)=100; skipped block deltas not applied
    if (e.eventTime != 105) pass = false;
    if (e.timeline != r5) pass = false;
    if (*e.timeline != 0) pass = false;
    if (e.frame != 11) pass = false;
    if (!e.done) pass = false;

    FreeEffect(&e);
    file.pdat = NULL;
    file.dwSize = 0;
    delete[] dat;
    return pass;
}

// Synthetic DAT with several chunks back to back (root next=1). Each chunk's
// size must be a multiple of 16.
static BYTE* MakeDatWithChunks(const DWORD* ids, const int* types,
                               const DWORD* sizes, int count)
{
    DWORD total = 16;
    for (int i = 0; i < count; i++) total += sizes[i];
    BYTE* buf = new BYTE[total];
    ZeroMemory(buf, total);
    *(DWORD*)(buf + 0) = 0x746F6F72u;        // 'root'
    *(DWORD*)(buf + 4) = 1u | (1u << 7);     // root: type 1, next 1
    DWORD off = 16;
    for (int i = 0; i < count; i++) {
        BYTE* c = buf + off;
        *(DWORD*)(c + 0) = ids[i];
        *(DWORD*)(c + 4) = (DWORD)types[i] | ((sizes[i] / 16) << 7);
        off += sizes[i];
    }
    return buf;
}

// Minimal type-5 group chunk body: list2 = one type 1 record (kind nulp).
static void InitSimpleGroupChunk(BYTE* chunk, DWORD chunkSize, DWORD chunkId)
{
    ZeroMemory(chunk + 0x90, chunkSize - 0x90);
    *(DWORD*)(chunk + 0) = chunkId;
    *(WORD*)(chunk + 0x76) = 59;     // spawnPeriod = 1.0s
    chunk[0x78] = 0;                 // spawnCount = 1
    chunk[0x79] = 0;
    *(DWORD*)(chunk + 0x80) = 0x90;  // list1 terminator (zeroed payload start)
    *(DWORD*)(chunk + 0x84) = 0x94;  // list2 type 1 record
    *(DWORD*)(chunk + 0x88) = 0xBC;  // list3 terminator
    *(DWORD*)(chunk + 0x8C) = 0xC0;  // list4 terminator
    BYTE* rec = chunk + 0x94;
    rec[0] = 1;
    rec[1] = 9;                      // 36 bytes
    memcpy(rec + 0x0C, "nulp", 4);
    rec[0x20] = 0;                   // extraBytes
    rec[0x21] = 0x57;                // kind nulp (no element)
    *(WORD*)(rec + 0x22) = 120;      // lifetime 2.0s
}

// Minimal type-7 sub-schedule chunk: main header with an empty timeline at
// chunk+0x30 (op 0 terminator).
static void InitEmptyTimelineChunk(BYTE* chunk, DWORD chunkId)
{
    ZeroMemory(chunk + 0x10, 0xF0); // keep id/flags set by MakeDatWithChunks
    *(DWORD*)(chunk + 0) = chunkId;
    *(DWORD*)(chunk + 0x24) = 0x30;  // timeline offset
    *(DWORD*)(chunk + 0x2C) = 0;     // duration frames
    // chunk+0x30 is op 0 terminator (zeroed)
}

// Timeline op 0x3F '?' (AltanaView FUN_004103d0, branch at 0x410575):
// behaves like 0x02 but takes the group ID from rec+0x10 (the two-ID payload
// has an unused old ID at rec+8). Verify the created group matches 0x02.
static bool TestTimeline0x3fGroup()
{
    const DWORD grp1 = 0x31707267u; // 'grp1'
    const DWORD grp2 = 0x32707267u; // 'grp2'
    DWORD ids[2] = { grp1, grp2 };
    int types[2] = { 5, 5 };
    DWORD sizes[2] = { 0x100, 0x100 };
    BYTE* dat = MakeDatWithChunks(ids, types, sizes, 2);
    InitSimpleGroupChunk(dat + 16, 0x100, grp1);
    InitSimpleGroupChunk(dat + 16 + 0x100, 0x100, grp2);
    FFXIFile file;
    file.pdat = dat;
    file.dwSize = 16 + 0x200;

    // 0x02 reference: single ID at rec+8 creates grp2.
    BYTE tl02[32];
    ZeroMemory(tl02, sizeof(tl02));
    tl02[0] = 0x02; tl02[1] = 4; *(WORD*)(tl02 + 4) = 0; *(WORD*)(tl02 + 6) = 60;
    *(DWORD*)(tl02 + 8) = grp2;
    Effect e02;
    e02.mainChunk = dat + 16;
    e02.timeline = tl02;
    e02.file = &file;

    // 0x3F: rec+8 = grp1 (old ID, ignored), rec+0x10 = grp2 (created).
    BYTE tl3f[40];
    ZeroMemory(tl3f, sizeof(tl3f));
    tl3f[0] = 0x3F; tl3f[1] = 7; *(WORD*)(tl3f + 4) = 0; *(WORD*)(tl3f + 6) = 60;
    *(DWORD*)(tl3f + 8) = grp1;
    *(DWORD*)(tl3f + 0x10) = grp2;
    Effect e3f;
    e3f.mainChunk = dat + 16;
    e3f.timeline = tl3f;
    e3f.file = &file;

    bool pass = true;
    if (UpdateEffectFrame(&e02) != TRUE || UpdateEffectFrame(&e3f) != TRUE) pass = false;
    if ((int)e02.groups.size() != 1 || (int)e3f.groups.size() != 1) pass = false;
    if ((int)e02.groups.size() == 1 && (int)e3f.groups.size() == 1) {
        EffectGroup* a = e02.groups[0];
        EffectGroup* b = e3f.groups[0];
        if (!a || !b) {
            pass = false;
        } else {
            if (b->id != grp2) pass = false;                  // rec+0x10 used
            if (b->chunk != dat + 16 + 0x100) pass = false;   // grp2 chunk
            if (!Approx(b->durationSec, a->durationSec)) pass = false;
            if (!Approx(b->spawnPeriodSec, a->spawnPeriodSec)) pass = false;
            if (b->spawnCount != a->spawnCount) pass = false;
        }
    }
    if (e3f.timeline != tl3f + 28) pass = false;
    if (*e3f.timeline != 0) pass = false;
    if (e3f.frame != 1) pass = false;

    FreeEffect(&e02);
    FreeEffect(&e3f);
    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    return pass;
}

// Timeline op 0x3B ';' (AltanaView FUN_004103d0, branch at 0x410719):
// creates a sub-schedule from a type-7 chunk (FUN_00410350) using the common
// context, catch-up updates it, then sets done (+0x20), ending the current
// timeline. The 0x02 after 0x3B must not run; the 0x02 before it did.
static bool TestTimeline0x3bTerminates()
{
    const DWORD grp1 = 0x31707267u; // 'grp1'
    const DWORD sub1 = 0x31627573u; // 'sub1'
    const DWORD grp2 = 0x32707267u; // 'grp2'
    DWORD ids[3] = { grp1, sub1, grp2 };
    int types[3] = { 5, 7, 5 };
    DWORD sizes[3] = { 0x100, 0x100, 0x100 };
    BYTE* dat = MakeDatWithChunks(ids, types, sizes, 3);
    InitSimpleGroupChunk(dat + 16, 0x100, grp1);
    InitEmptyTimelineChunk(dat + 16 + 0x100, sub1);
    InitSimpleGroupChunk(dat + 16 + 0x200, 0x100, grp2);
    FFXIFile file;
    file.pdat = dat;
    file.dwSize = 16 + 0x300;
    BYTE* sharedChunks[1] = { dat + 16 + 0x100 };
    ChunkList sharedList = { sharedChunks, 1 };
    FileContext sharedCtx = { &sharedList };

    BYTE timeline[64];
    ZeroMemory(timeline, sizeof(timeline));
    BYTE* r0 = timeline;        // 0x02 create grp1
    r0[0] = 0x02; r0[1] = 4; *(WORD*)(r0 + 4) = 0; *(WORD*)(r0 + 6) = 60;
    *(DWORD*)(r0 + 8) = grp1;
    BYTE* r1 = timeline + 16;   // 0x3B spawn sub1 then terminate
    r1[0] = 0x3B; r1[1] = 4; *(WORD*)(r1 + 4) = 0; *(WORD*)(r1 + 6) = 0;
    *(DWORD*)(r1 + 8) = sub1;
    BYTE* r2 = timeline + 32;   // 0x02 create grp2 (must not be processed)
    r2[0] = 0x02; r2[1] = 4; *(WORD*)(r2 + 4) = 0; *(WORD*)(r2 + 6) = 60;
    *(DWORD*)(r2 + 8) = grp2;
    BYTE* r3 = timeline + 48;   // terminator
    r3[0] = 0;

    Effect e;
    e.mainChunk = dat + 16;
    e.timeline = timeline;
    e.eventTime = 0;
    e.frame = 0;
    e.file = &file;
    e.fileContext = &sharedCtx;

    bool pass = true;
    if (UpdateEffectFrame(&e) != TRUE) pass = false;
    if ((int)e.groups.size() != 1) pass = false;
    if ((int)e.subEffects.size() != 1) pass = false;
    if ((int)e.groups.size() == 1 && e.groups[0]) {
        if (e.groups[0]->id != grp1) pass = false; // grp2 was not created
    } else {
        pass = false;
    }
    if ((int)e.subEffects.size() == 1 && e.subEffects[0]) {
        if (e.subEffects[0]->mainChunk != dat + 16 + 0x100) pass = false;
        if (e.subEffects[0]->file != &file) pass = false;
    } else {
        pass = false;
    }
    if (e.timeline != r3) pass = false;
    if (*e.timeline != 0) pass = false;
    if (e.eventTime != 0) pass = false;
    if (e.frame != 1) pass = false;

    // Terminated timeline stays terminated even if time is rewound.
    e.frame = 0;
    e.eventTime = 0;
    if (UpdateEffectFrame(&e) != TRUE) pass = false;
    if ((int)e.groups.size() != 1 || (int)e.subEffects.size() != 1) pass = false;
    if (e.timeline != r3) pass = false;

    FreeEffect(&e);
    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    return pass;
}

// Timeline op 0x57 'W': resolves a type-7 reference and spawns a sub-schedule
// without terminating the timeline. Timeline op 0x05: a 40-byte world action
// record (FUN_0040ab60 -> type 0x2b animation objects) that is skipped with a
// one-time log while time still advances normally.
static bool TestTimeline0x57And0x05()
{
    const DWORD grp1 = 0x31707267u; // 'grp1'
    const DWORD sub1 = 0x31627573u; // 'sub1'
    DWORD ids[2] = { grp1, sub1 };
    int types[2] = { 5, 7 };
    DWORD sizes[2] = { 0x100, 0x100 };
    BYTE* dat = MakeDatWithChunks(ids, types, sizes, 2);
    InitSimpleGroupChunk(dat + 16, 0x100, grp1);
    InitEmptyTimelineChunk(dat + 16 + 0x100, sub1);
    FFXIFile file;
    file.pdat = dat;
    file.dwSize = 16 + 0x200;
    BYTE* worldChunks[1] = { dat + 16 + 0x100 };
    ChunkList worldList = { worldChunks, 1 };
    FileContext worldCtx = { &worldList };
    RuntimeContext runtimeCtx;
    ZeroMemory(&runtimeCtx, sizeof(runtimeCtx));
    runtimeCtx.contexts[0] = &worldCtx;
    runtimeCtx.contextCount = 1;

    BYTE timeline[96];
    ZeroMemory(timeline, sizeof(timeline));
    BYTE* r0 = timeline;        // 0x57 spawn sub1, continue
    r0[0] = 0x57; r0[1] = 4; *(WORD*)(r0 + 4) = 0; *(WORD*)(r0 + 6) = 0;
    *(DWORD*)(r0 + 8) = sub1;
    BYTE* r1 = timeline + 16;   // 0x05 world action, skipped
    r1[0] = 0x05; r1[1] = 10; *(WORD*)(r1 + 4) = 0; *(WORD*)(r1 + 6) = 60;
    memcpy(r1 + 8, "ws0?", 4);
    r1[0x1e] = 1;
    BYTE* r2 = timeline + 56;   // 0x02 create grp1 (still processed)
    r2[0] = 0x02; r2[1] = 4; *(WORD*)(r2 + 4) = 0; *(WORD*)(r2 + 6) = 60;
    *(DWORD*)(r2 + 8) = grp1;
    BYTE* r3 = timeline + 72;   // terminator
    r3[0] = 0;

    Effect e;
    e.mainChunk = dat + 16;
    e.timeline = timeline;
    e.eventTime = 0;
    e.frame = 0;
    e.file = &file;
    e.worldContext = &runtimeCtx;

    bool pass = true;
    if (UpdateEffectFrame(&e) != TRUE) pass = false;
    if ((int)e.subEffects.size() != 1) pass = false;
    if ((int)e.subEffects.size() == 1 && e.subEffects[0] && e.subEffects[0]->mainChunk != dat + 16 + 0x100) pass = false;
    if ((int)e.groups.size() != 1) pass = false;
    if (e.timeline != r3) pass = false;
    if (e.eventTime != 0) pass = false;
    if (e.frame != 1) pass = false;

    FreeEffect(&e);
    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    return pass;
}

static bool TestTransformTableInit()
{
    BYTE table[8 * 0x1a];
    ZeroMemory(table, sizeof(table));
    GroupTransformEntry* ent = (GroupTransformEntry*)(table + 7 * 0x1a);
    ent->slotIndex = 0;
    ent->tx = 1.0f; ent->ty = 2.0f; ent->tz = 3.0f;
    BYTE slots[0x28 + 0xa8];
    ZeroMemory(slots, sizeof(slots));
    D3DXMATRIX slot;
    D3DXMatrixScaling(&slot, 2.0f, 2.0f, 2.0f);
    memcpy(slots + 0x28, &slot, sizeof(slot));
    AltanaTransformTableOwner owner;
    ZeroMemory(&owner, sizeof(owner));
    owner.entries = (const GroupTransformEntry*)table;
    owner.externalValue = NULL;
    AltanaTransformContext tc;
    ZeroMemory(&tc, sizeof(tc));
    tc.owner = &owner;
    tc.slotsBase = slots;
    tc.slotCount = 1;
    AltanaTransformRoot root;
    ZeroMemory(&root, sizeof(root));
    root.transformContext = &tc;
    Effect e;
    e.transformRoot = &root;

    bool pass = true;
    EffectGroup g;
    g.runContext = &e;
    g.headerFlags = 0x71; // bits0-1=1, index=7, bit3 clear
    InitGroupTransform(&g);
    if (!Approx(g.transform[0], 1.0f) || !Approx(g.transform[5], 1.0f) ||
        !Approx(g.transform[10], 1.0f) || !Approx(g.transform[12], 2.0f) ||
        !Approx(g.transform[13], 4.0f) || !Approx(g.transform[14], 6.0f)) pass = false;

    ZeroMemory(g.transform, sizeof(g.transform));
    g.headerFlags = 0x79; // bit3 set: keep slot linear diag 2
    InitGroupTransform(&g);
    if (!Approx(g.transform[0], 2.0f) || !Approx(g.transform[5], 2.0f) ||
        !Approx(g.transform[10], 2.0f)) pass = false;

    ZeroMemory(g.transform, sizeof(g.transform));
    g.runContext = NULL;
    InitGroupTransform(&g);
    for (int i = 0; i < 16; i++)
        if (!Approx(g.transform[i], (i % 5 == 0) ? 1.0f : 0.0f)) pass = false;
    return pass;
}

static bool TestAltanaDefaultContext()
{
    BYTE mainChunk[0x100];
    ZeroMemory(mainChunk, sizeof(mainChunk));
    *(DWORD*)(mainChunk + 4) = 7u | ((0x100u / 16u) << 7); // type 7, 0x100 bytes
    Effect e;
    if (!SetupMainChunk(&e, mainChunk)) return false;
    if (!e.transformRoot) return false;

    EffectGroup g;
    g.runContext = &e;
    g.headerFlags = 0x08005552u; // &3==2, index=(>>10)&0x3f=21, bit3=0
    InitGroupTransform(&g);

    bool pass = true;
    if (!Approx(g.transform[0], 1.0f) || !Approx(g.transform[5], 1.0f) ||
        !Approx(g.transform[10], 1.0f)) pass = false;
    if (!Approx(g.transform[12], 0.0f) ||
        !Approx(g.transform[13], -0.65f) ||
        !Approx(g.transform[14], 0.0f)) pass = false;

    const GroupTransformEntry* ent = GetAltanaTransformEntry(&g, 21);
    if (!ent || ent->slotIndex != 0 || !Approx(ent->tx, 0.0f) ||
        !Approx(ent->ty, -0.65f) || !Approx(ent->tz, 0.0f)) pass = false;

    const D3DXMATRIX* slot = GetAltanaSlotMatrix(&g, 0);
    if (!slot || !Approx(slot->_11, 0.0f) || !Approx(slot->_13, 1.0f) ||
        !Approx(slot->_22, 1.0f) || !Approx(slot->_31, -1.0f)) pass = false;

    if (!Approx(GetAltanaExternalValue(&g), -1.04f)) pass = false;
    return pass;
}

static bool TestRuntimeExternal72()
{
    const DWORD chunkSize = 0x200;
    const DWORD id = 0x31707267u;
    BYTE* chunk = NULL;
    BYTE* dat = MakeDatWithGroupChunk(id, chunkSize, &chunk);
    *(DWORD*)(chunk + 0x80) = 0x90; // list1 terminator
    *(DWORD*)(chunk + 0x84) = 0x94; // list2
    *(DWORD*)(chunk + 0x88) = 0xCC; // list3 terminator
    *(DWORD*)(chunk + 0x8C) = 0xD0; // list4 terminator
    BYTE* rec = chunk + 0x94;
    rec[0] = 1; rec[1] = 9;
    memcpy(rec + 0x0C, "nulp", 4);
    rec[0x20] = 0; rec[0x21] = 0x57;
    *(WORD*)(rec + 0x22) = 120;
    BYTE* extRec = chunk + 0xB8; // 0x72 record (16 bytes)
    extRec[0] = 0x72; extRec[1] = 4;
    *(float*)(extRec + 4) = 1.0f;
    BYTE* term = chunk + 0xC8;
    term[0] = 0;

    FFXIFile file;
    ZeroMemory(&file, sizeof(file));
    file.pdat = dat;
    file.dwSize = 16 + chunkSize;

    float external = 4.0f;
    AltanaTransformTableOwner owner;
    ZeroMemory(&owner, sizeof(owner));
    owner.externalValue = &external;
    AltanaTransformContext tc;
    ZeroMemory(&tc, sizeof(tc));
    tc.owner = &owner;
    AltanaTransformRoot root;
    ZeroMemory(&root, sizeof(root));
    root.transformContext = &tc;
    Effect e;
    e.transformRoot = &root;

    EffectGroup g;
    g.runContext = &e;
    bool pass = true;
    if (LoadEffectGroup(&g, &file, (int)id) != TRUE) pass = false;
    if (!Approx(g.groundValue, 2.0f)) pass = false;
    FreeGroupData(&g);

    EffectGroup g2;
    if (LoadEffectGroup(&g2, &file, (int)id) != TRUE) pass = false;
    if (!Approx(g2.groundValue, 1.0f)) pass = false;
    FreeGroupData(&g2);

    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    return pass;
}

static bool TestAltanaCamera()
{
    D3DXMATRIX view, proj;
    if (!BuildAltanaCamera(&view, &proj)) return false;
    bool pass = true;
    if (!Approx(proj._11, 1.372866f) || !Approx(proj._22, 1.830488f)) pass = false;
    if (!Approx(proj._33, -1.001957f) || !Approx(proj._34, -1.0f)) pass = false;
    if (!Approx(proj._43, -0.125245f)) pass = false;
    if (!Approx(view._41, 0.419390f) || !Approx(view._42, -0.694790f) ||
        !Approx(view._43, -4.013391f)) pass = false;

    D3DXMATRIX basis, vrot;
    float eye[3];
    GetCameraBasisAndEye(&basis, eye);
    if (!Approx(eye[0], 3.752995f) || !Approx(eye[1], -1.49013f) ||
        !Approx(eye[2], 0.678575f)) pass = false;
    memcpy(&vrot, &view, sizeof(vrot));
    vrot._41 = vrot._42 = vrot._43 = 0.0f;
    D3DXMATRIX prod;
    D3DXMatrixMultiply(&prod, &basis, &vrot);
    if (!Approx(prod._11, 1.0f) || !Approx(prod._22, -1.0f) ||
        !Approx(prod._33, -1.0f)) pass = false;
    if (!Approx(prod._12, 0.0f) || !Approx(prod._21, 0.0f) ||
        !Approx(prod._13, 0.0f) || !Approx(prod._31, 0.0f) ||
        !Approx(prod._23, 0.0f) || !Approx(prod._32, 0.0f)) pass = false;
    D3DXMATRIX inv;
    if (D3DXMatrixInverse(&inv, NULL, &view)) {
        if (!Approx(inv._41, 3.752995f) || !Approx(inv._42, -1.49013f) ||
            !Approx(inv._43, 0.678575f)) pass = false;
    } else pass = false;
    float fwd[3];
    GetDefaultCameraForward(fwd);
    if (!Approx(fwd[0], -0.938802f) || !Approx(fwd[1], 0.20173f) ||
        !Approx(fwd[2], -0.279194f)) pass = false;
    return pass;
}

static void InitTestParticle(BYTE* p, float px, float py, float pz)
{
    ZeroMemory(p, PARTICLE_BASE_BYTES);
    ChanWord* w = (ChanWord*)p;
    for (int i = 0; i < 4; i++) {
        w[0 + i * 5].f = 1.0f;          // input group-transform copy
        w[P_DW_MATRIX + i * 5].f = 1.0f; // draw matrix output
    }
    w[P_DW_SCALE].f = w[P_DW_SCALE + 1].f = w[P_DW_SCALE + 2].f = 1.0f;
    w[P_DW_POS].f = px; w[P_DW_POS + 1].f = py; w[P_DW_POS + 2].f = pz;
}

static bool TestBuildParticleMatrix()
{
    BYTE p[PARTICLE_BASE_BYTES];
    EffectGroup g;
    for (int i = 0; i < 16; i++) g.transform[i] = (i % 5 == 0) ? 1.0f : 0.0f;
    g.anchor[0] = 1.0f; g.anchor[1] = 2.0f; g.anchor[2] = 3.0f;
    bool pass = true;

    // 1) P_world = TransformCoord(anchor+pos, particle[0x00..0x0F])
    InitTestParticle(p, 4.0f, 5.0f, 6.0f);
    ChanWord* w = (ChanWord*)p;
    w[0 + 12].f = 10.0f;
    BuildParticleMatrix(&g, p, false, false);
    if (!Approx(w[P_DW_MATRIX + 12].f, 15.0f) ||
        !Approx(w[P_DW_MATRIX + 13].f, 7.0f) ||
        !Approx(w[P_DW_MATRIX + 14].f, 9.0f)) pass = false;

    // 2) low nibble 0xD: local * group transform, no ground/camera
    InitTestParticle(p, 0.0f, 0.0f, 0.0f);
    g.groupFlags = 0xDu;
    g.anchor[0] = g.anchor[1] = g.anchor[2] = 0.0f;
    ZeroMemory(g.transform, sizeof(g.transform));
    for (int i = 0; i < 4; i++) g.transform[i * 5] = 1.0f;
    g.transform[12] = 2.0f;
    BuildParticleMatrix(&g, p, true, true);
    if (!Approx(w[P_DW_MATRIX + 12].f, 2.0f)) pass = false;

    // 3) headerFlags bit3: local * particle[0x00..0x0F]
    InitTestParticle(p, 0.0f, 0.0f, 0.0f);
    w[0].f = 2.0f; w[0 + 5].f = 2.0f;
    w[0 + 10].f = 2.0f; w[0 + 12].f = 10.0f;
    g.groupFlags = 0;
    g.headerFlags = 8;
    BuildParticleMatrix(&g, p, false, false);
    if (!Approx(w[P_DW_MATRIX].f, 2.0f) ||
        !Approx(w[P_DW_MATRIX + 12].f, 10.0f)) pass = false;

    // 4) 0x40 uses TransformNormal (translation ignored) and builds an
    // orthonormal basis.
    InitTestParticle(p, 0.0f, 0.0f, 0.0f);
    g.groupFlags = 0x40;
    g.headerFlags = 0;
    g.anchor[0] = g.anchor[1] = g.anchor[2] = 0.0f;
    w[0x3D].f = 0.0f; w[0x3E].f = 1.0f; w[0x3F].f = 0.0f;
    w[0 + 12].f = 5.0f; // must not affect the normal direction
    BuildParticleMatrix(&g, p, false, false);
    float r0[3] = { w[P_DW_MATRIX].f, w[P_DW_MATRIX + 1].f, w[P_DW_MATRIX + 2].f };
    float r1[3] = { w[P_DW_MATRIX + 4].f, w[P_DW_MATRIX + 5].f, w[P_DW_MATRIX + 6].f };
    float r2[3] = { w[P_DW_MATRIX + 8].f, w[P_DW_MATRIX + 9].f, w[P_DW_MATRIX + 10].f };
    float len0 = sqrtf(r0[0]*r0[0] + r0[1]*r0[1] + r0[2]*r0[2]);
    float len1 = sqrtf(r1[0]*r1[0] + r1[1]*r1[1] + r1[2]*r1[2]);
    float len2 = sqrtf(r2[0]*r2[0] + r2[1]*r2[1] + r2[2]*r2[2]);
    if (!Approx(len0, 1.0f) || !Approx(len1, 1.0f) || !Approx(len2, 1.0f)) pass = false;
    if (!Approx(r0[0]*r1[0] + r0[1]*r1[1] + r0[2]*r1[2], 0.0f)) pass = false;

    // 5) ground correction: out = Scaling(factor) * out, then
    //    translation -= ground * normalize(eye - P_world).
    //    Translation stays P_world before the subtraction (it must not be
    //    multiplied by the scale matrix).
    InitTestParticle(p, 0.0f, 0.0f, 0.0f);
    g.groupFlags = 0;
    g.groundValue = 1.0f;
    g.anchor[0] = 1.0f; g.anchor[1] = 2.0f; g.anchor[2] = 3.0f;
    BuildParticleMatrix(&g, p, false, true);
    float eye[3];
    GetCameraBasisAndEye(NULL, eye);
    float dx = eye[0] - 1.0f, dy = eye[1] - 2.0f, dz = eye[2] - 3.0f;
    float len = sqrtf(dx*dx + dy*dy + dz*dz);
    if (len > 0.0f) {
        float factor = (len + 1.0f) / len;
        if (!Approx(w[P_DW_MATRIX].f, factor)) pass = false;
        if (!Approx(w[P_DW_MATRIX + 12].f, 1.0f - dx / len)) pass = false;
        if (!Approx(w[P_DW_MATRIX + 13].f, 2.0f - dy / len)) pass = false;
        if (!Approx(w[P_DW_MATRIX + 14].f, 3.0f - dz / len)) pass = false;
    }
    return pass;
}

static bool TestFrameUpdateGroupCopy()
{
    BYTE payload[4] = {0, 0, 0, 0};
    EffectGroup g;
    g.list[2] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = PARTICLE_BASE_BYTES;
    BYTE* particles = InitTestParticles(g, PARTICLE_BASE_BYTES, 1);
    InitTestParticle(particles, 0.0f, 0.0f, 0.0f);
    g.lifetimeSec = 1.0f;
    ZeroMemory(g.transform, sizeof(g.transform));
    for (int i = 0; i < 4; i++) g.transform[i * 5] = 1.0f;
    g.transform[12] = 3.0f;
    ChanWord* w = (ChanWord*)particles;
    w[0 + 12].f = 7.0f;
    bool pass = true;

    // FUN_0040f4b0 updates particle[0x00..0x0F] but never builds the
    // particle's own draw matrix (FUN_0040e300 does that at draw time).
    w[P_DW_MATRIX + 12].f = 9.0f;
    g.groupFlags = 0x00800000u;
    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);
    if (!Approx(w[0 + 12].f, 7.0f)) pass = false;
    if (!Approx(w[P_DW_MATRIX + 12].f, 9.0f)) pass = false;

    InitTestParticle(particles, 0.0f, 0.0f, 0.0f);
    w[0 + 12].f = 7.0f;
    w[P_DW_MATRIX + 12].f = 9.0f;
    g.groupFlags = 0;
    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);
    if (!Approx(w[0 + 12].f, 3.0f)) pass = false;
    if (!Approx(w[P_DW_MATRIX + 12].f, 9.0f)) pass = false;
    return pass;
}

static bool TestTimelineRemainingTime()
{
    const DWORD grp1 = 0x31707267u;
    DWORD ids[1] = { grp1 };
    int types[1] = { 5 };
    DWORD sizes[1] = { 0x100 };
    BYTE* dat = MakeDatWithChunks(ids, types, sizes, 1);
    InitSimpleGroupChunk(dat + 16, 0x100, grp1);
    FFXIFile file; ZeroMemory(&file, sizeof(file));
    file.pdat = dat; file.dwSize = 16 + 0x100;

    BYTE timeline[40];
    ZeroMemory(timeline, sizeof(timeline));
    BYTE* r0 = timeline;
    r0[0] = 0x02; r0[1] = 3; *(WORD*)(r0 + 4) = 0; *(WORD*)(r0 + 6) = 60;
    *(DWORD*)(r0 + 8) = grp1;
    BYTE* r1 = timeline + 12;
    r1[0] = 0x69; r1[1] = 3; *(WORD*)(r1 + 4) = 5;
    timeline[24] = 0;

    Effect e; e.mainChunk = dat + 16; e.timeline = timeline; e.file = &file;
    bool pass = true;
    if (UpdateEffectFrame(&e) != TRUE) pass = false;
    if ((int)e.groups.size() != 1) pass = false;
    if (!Approx(e.remainingTime, 4.0f / 60.0f)) pass = false;
    if (!e.done) pass = false;
    if (e.eventTime != 5 || e.frame != 1) pass = false;
    if ((int)e.groups.size() == 1 && e.groups[0] &&
        !Approx(e.groups[0]->frameAccum, 1.0f / 60.0f)) pass = false;

    // done timelines ignore rewound cursors/time.
    e.timeline = timeline;
    e.remainingTime = 0.0f;
    if (UpdateEffectFrame(&e) != TRUE) pass = false;
    if ((int)e.groups.size() != 1 || (int)e.subEffects.size() != 0) pass = false;

    FreeEffect(&e);
    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    return pass;
}

static bool TestTimelineCatchUp()
{
    const DWORD grp1 = 0x31707267u;
    const DWORD sub1 = 0x31627573u;
    DWORD ids[2] = { grp1, sub1 };
    int types[2] = { 5, 7 };
    DWORD sizes[2] = { 0x100, 0x100 };
    BYTE* dat = MakeDatWithChunks(ids, types, sizes, 2);
    InitSimpleGroupChunk(dat + 16, 0x100, grp1);
    InitEmptyTimelineChunk(dat + 16 + 0x100, sub1);
    FFXIFile file; ZeroMemory(&file, sizeof(file));
    file.pdat = dat; file.dwSize = 16 + 0x200;
    BYTE* sharedChunks[1] = { dat + 16 + 0x100 };
    ChunkList sharedList = { sharedChunks, 1 };
    FileContext sharedCtx = { &sharedList };

    BYTE timeline[48];
    ZeroMemory(timeline, sizeof(timeline));
    BYTE* r0 = timeline;
    r0[0] = 0x02; r0[1] = 4; *(WORD*)(r0 + 4) = 0; *(WORD*)(r0 + 6) = 60;
    *(DWORD*)(r0 + 8) = grp1;
    BYTE* r1 = timeline + 16;
    r1[0] = 0x3B; r1[1] = 4; *(WORD*)(r1 + 4) = 0; *(WORD*)(r1 + 6) = 0;
    *(DWORD*)(r1 + 8) = sub1;
    timeline[32] = 0;

    Effect e; e.mainChunk = dat + 16; e.timeline = timeline; e.file = &file;
    e.fileContext = &sharedCtx;
    AltanaTransformRoot root;
    ZeroMemory(&root, sizeof(root));
    e.transformRoot = &root;
    e.remainingTime = -9.0f / 60.0f;
    bool pass = true;
    if (UpdateEffectFrame(&e) != TRUE) pass = false;
    if ((int)e.groups.size() != 1 || (int)e.subEffects.size() != 1) pass = false;
    if (!e.done) pass = false;
    if (e.transformRoot != &root) pass = false;
    if ((int)e.groups.size() == 1 && e.groups[0] &&
        !Approx(e.groups[0]->frameAccum, 10.0f / 60.0f)) pass = false;
    if ((int)e.subEffects.size() == 1 && e.subEffects[0] &&
        e.subEffects[0]->parentTimeline != &e) pass = false;
    if ((int)e.subEffects.size() == 1 && e.subEffects[0] &&
        e.subEffects[0]->transformRoot != e.transformRoot) pass = false;

    FreeEffect(&e);
    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    return pass;
}

static bool TestResolveRuntimeChunk()
{
    BYTE c1[16]; ZeroMemory(c1, sizeof(c1));
    BYTE c2[16]; ZeroMemory(c2, sizeof(c2));
    *(DWORD*)c1 = 0x31736273u; *(DWORD*)(c1 + 4) = 7;
    *(DWORD*)c2 = 0x32627573u; *(DWORD*)(c2 + 4) = 7;
    BYTE* chunks[2] = { c1, c2 };
    ChunkList cl; cl.chunks = chunks; cl.count = 2;
    FileContext fc; fc.chunkList = &cl;
    RuntimeContext rc; ZeroMemory(&rc, sizeof(rc));
    rc.contexts[0] = &fc; rc.contextCount = 1;
    FileContext* outCtx = NULL; BYTE* outChunk = NULL;
    if (!ResolveRuntimeChunk(&rc, 0x32627573u, 7, &outCtx, &outChunk)) return false;
    if (outCtx != &fc || outChunk != c2) return false;
    if (ResolveRuntimeChunk(&rc, 0x32627573u, 5, &outCtx, &outChunk)) return false;
    if (ResolveRuntimeChunk(NULL, 0x32627573u, 7, &outCtx, &outChunk)) return false;
    return true;
}

static bool TestTargetSchedule0x3C()
{
    const DWORD sub1 = 0x31627573u;
    DWORD ids[1] = { sub1 };
    int types[1] = { 7 };
    DWORD sizes[1] = { 0x100 };
    BYTE* dat = MakeDatWithChunks(ids, types, sizes, 1);
    InitEmptyTimelineChunk(dat + 16, sub1);
    FFXIFile file; ZeroMemory(&file, sizeof(file));
    file.pdat = dat; file.dwSize = 16 + 0x100;
    BYTE* sharedChunks[1] = { dat + 16 };
    ChunkList sharedList = { sharedChunks, 1 };
    FileContext sharedCtx = { &sharedList };

    BYTE timeline[32];
    ZeroMemory(timeline, sizeof(timeline));
    timeline[0] = 0x3C; timeline[1] = 4;
    *(WORD*)(timeline + 4) = 0;
    *(DWORD*)(timeline + 8) = sub1;
    timeline[16] = 0;

    Effect e; e.mainChunk = dat + 16; e.timeline = timeline; e.file = &file;
    e.fileContext = &sharedCtx;
    bool pass = true;
    if (UpdateEffectFrame(&e) != TRUE) pass = false;
    if ((int)e.subEffects.size() != 0 || e.done) pass = false;

    Effect e2; e2.mainChunk = dat + 16; e2.timeline = timeline; e2.file = &file;
    e2.fileContext = &sharedCtx;
    e2.targetScheduleEnabled = true;
    if (UpdateEffectFrame(&e2) != TRUE) pass = false;
    if ((int)e2.subEffects.size() != 1 || !e2.done) pass = false;
    if ((int)e2.subEffects.size() == 1 && e2.subEffects[0] &&
        e2.subEffects[0]->parentTimeline != &e2) pass = false;

    FreeEffect(&e); FreeEffect(&e2);
    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
    return pass;
}

static bool TestElementCWeights()
{
    float out[4];
    float w1[4] = { 1.0f, 1.0f, 0.0f, 0.0f };
    NormalizeElementCWeights(w1, 2, out);
    if (!Approx(out[0], 0.5f) || !Approx(out[1], 0.5f)) return false;
    float w0[4] = { 0, 0, 0, 0 };
    NormalizeElementCWeights(w0, 2, out);
    for (int i = 0; i < 4; i++) if (out[i] != 0.0f) return false;
    NormalizeElementCWeights(w1, 5, out);
    for (int i = 0; i < 4; i++) if (out[i] != 0.0f) return false;

    float b0[3] = { 1, 2, 3 }, b1[3] = { 5, 6, 7 };
    const float* base[4] = { b0, b1, NULL, NULL };
    float nw[4] = { 0.25f, 0.75f, 0, 0 };
    float p[3];
    BlendElementCPosition(base, 2, nw, 0, p);
    if (!Approx(p[0], 4.0f) || !Approx(p[1], 5.0f) || !Approx(p[2], 6.0f)) return false;
    return true;
}

static bool TestElementCSetup()
{
    BYTE chunk[0x200];
    ZeroMemory(chunk, sizeof(chunk));
    *(DWORD*)(chunk + 4) = 0x25u | ((0x200u / 16u) << 7);
    chunk[0x12] = 2;                 // weightCount
    *(WORD*)(chunk + 0x14) = 2;      // w2c
    *(WORD*)(chunk + 0x16) = 2;      // w2e (must equal)
    *(WORD*)(chunk + 0x1a) = 1;      // triCount
    // texture id at +0x20..+0x2f (zeros)
    float* b0 = (float*)(chunk + 0x30);
    b0[0] = 1; b0[1] = 2; b0[2] = 3;
    b0[3] = 4; b0[4] = 5; b0[5] = 6;
    float* b1 = (float*)(chunk + 0x30 + 32);
    b1[0] = 5; b1[1] = 6; b1[2] = 7;
    b1[3] = 8; b1[4] = 9; b1[5] = 10;
    BYTE* after = chunk + 0x30 + 64;
    DWORD* colors = (DWORD*)after;
    colors[0] = 0xFFFFFFFFu; colors[1] = 0xFFFFFFFFu; colors[2] = 0xFFFFFFFFu;
    float* uvs = (float*)(after + 12);
    uvs[0] = 0.25f; uvs[1] = 0.75f;
    WORD* ind = (WORD*)(after + 12 + 24);
    ind[0] = 0; ind[1] = 0; ind[2] = 0;

    EffectElementC c;
    if (c.Setup(chunk) != TRUE) return false;
    if (c.m_weightCount != 2 || c.m_triCount != 1) return false;
    if (c.m_posBase[0] != b0 || c.m_posBase[1] != b1) return false;
    if (c.m_colors != colors || c.m_uvs != uvs || c.m_indices != ind) return false;

    EffectElementC bad;
    BYTE badChunk[0x200];
    ZeroMemory(badChunk, sizeof(badChunk));
    *(DWORD*)(badChunk + 4) = 0x25u | ((0x200u / 16u) << 7);
    badChunk[0x12] = 0; // invalid
    if (bad.Setup(badChunk) != FALSE) return false;
    return true;
}

static bool TestElementTransformHelpers()
{
    D3DMATRIX t;
    D3DXMatrixTranslation((D3DXMATRIX*)&t, 10.0f, 20.0f, 30.0f);
    float p[3];
    TransformElementPosition(&t, 1.0f, 2.0f, 3.0f, p);
    if (!Approx(p[0], 11.0f) || !Approx(p[1], 22.0f) || !Approx(p[2], 33.0f)) return false;
    TransformElementPosition(NULL, 1.0f, 2.0f, 3.0f, p);
    if (!Approx(p[0], 1.0f) || !Approx(p[1], 2.0f) || !Approx(p[2], 3.0f)) return false;

    D3DXMATRIX particle, view, expected, rot, tmp, out;
    D3DXMatrixTranslation(&particle, 1.0f, 2.0f, 3.0f);
    BuildAltanaCamera(&view, NULL);
    float tp0[3] = { 0, 0, 0 };
    BuildElementANormalMatrix(&particle, &view, tp0, &out);
    D3DXMatrixMultiply(&expected, &particle, &view);
    for (int i = 0; i < 16; i++)
        if (!Approx(((float*)&out)[i], ((float*)&expected)[i])) return false;

    float tp[3] = { 0.2f, -0.3f, 0.4f };
    BuildElementANormalMatrix(&particle, &view, tp, &out);
    D3DXMatrixRotationYawPitchRoll(&rot, tp[1], tp[0], tp[2]);
    D3DXMatrixMultiply(&tmp, &particle, &view);
    D3DXMatrixMultiply(&expected, &tmp, &rot);
    for (int i = 0; i < 16; i++)
        if (!Approx(((float*)&out)[i], ((float*)&expected)[i])) return false;
    return true;
}

static void SetupListParticle(BYTE* p, int stride, float z)
{
    ZeroMemory(p, stride);
    ChanWord* w = (ChanWord*)p;
    for (int i = 0; i < 4; i++) {
        w[0 + i * 5].f = 1.0f;
        w[P_DW_MATRIX + i * 5].f = 1.0f;
    }
    w[P_DW_SCALE].f = w[P_DW_SCALE + 1].f = w[P_DW_SCALE + 2].f = 1.0f;
    w[P_DW_COLOR].f = w[P_DW_COLOR + 1].f = w[P_DW_COLOR + 2].f = 1.0f;
    w[P_DW_COLOR + 3].f = 1.0f;
    w[P_DW_RATIO].f = 0.5f;
    w[P_DW_POS].f = 0.0f; w[P_DW_POS + 1].f = 0.0f; w[P_DW_POS + 2].f = z;
}

static bool TestRenderListSort()
{
    const int count = 6;
    const int stride = PARTICLE_BASE_BYTES;
    EffectElementRing el;
    EffectGroup g;
    BYTE* buf = InitTestParticles(g, stride, count);
    SetupListParticle(buf + 0 * stride, stride, 1.0f);
    SetupListParticle(buf + 1 * stride, stride, 3.0f);
    SetupListParticle(buf + 2 * stride, stride, 2.0f);
    SetupListParticle(buf + 3 * stride, stride, 9.0f);
    ((ChanWord*)(buf + 3 * stride))[P_DW_COLOR + 3].f = 0.0f; // alpha 0
    SetupListParticle(buf + 4 * stride, stride, 8.0f);
    ((ChanWord*)(buf + 4 * stride))[P_DW_SCALE].f = 0.0f;
    ((ChanWord*)(buf + 4 * stride))[P_DW_SCALE + 1].f = 0.0f;
    ((ChanWord*)(buf + 4 * stride))[P_DW_SCALE + 2].f = 0.0f;
    SetupListParticle(buf + 5 * stride, stride, 7.0f);
    ((ChanWord*)(buf + 5 * stride))[P_DW_RATIO].f = 1.0f;

    g.element = &el;
    g.particles.SetCount(count);
    g.groupFlags = 0x200000u;
    float fwd[3] = { 0.0f, 0.0f, 1.0f };
    RenderList list;
    BuildRenderList(&g, &list, fwd);
    bool pass = true;
    if (list.Count() != 3) pass = false;
    if (list.Count() == 3) {
        float z0 = ((ChanWord*)list.particles[0])[P_DW_POS + 2].f;
        float z1 = ((ChanWord*)list.particles[1])[P_DW_POS + 2].f;
        float z2 = ((ChanWord*)list.particles[2])[P_DW_POS + 2].f;
        if (!Approx(z0, 3.0f) || !Approx(z1, 2.0f) || !Approx(z2, 1.0f)) pass = false;
        if (!Approx(((ChanWord*)list.particles[0])[P_DW_DEPTH].f, 3.0f)) pass = false;
        if (!Approx(((ChanWord*)list.particles[1])[P_DW_DEPTH].f, 2.0f)) pass = false;
        if (!Approx(((ChanWord*)list.particles[2])[P_DW_DEPTH].f, 1.0f)) pass = false;
    }
    // Rebuilding reuses the RAII list without duplicating entries.
    BuildRenderList(&g, &list, fwd);
    if (list.Count() != 3) pass = false;
    return pass;
}

static bool TestRenderListCapacity()
{
    const int count = 5;
    const int stride = PARTICLE_BASE_BYTES;
    EffectElementRing el;
    EffectGroup g;
    BYTE* buf = InitTestParticles(g, stride, count);
    for (int i = 0; i < count; i++) SetupListParticle(buf + i * stride, stride, (float)i);
    g.element = &el;
    g.particles.SetCount(count);
    g.groupFlags = 0x200000u;
    float fwd[3] = { 0.0f, 0.0f, 1.0f };
    RenderList list;
    BuildRenderList(&g, &list, fwd);
    bool pass = true;
    if (list.Count() != 5) pass = false;
    if (list.particles.capacity() < (size_t)list.Count()) pass = false;
    return pass;
}

static bool TestSpawn0x07()
{
    const int stride = PARTICLE_BASE_BYTES + 0x10;
    BYTE* particles = NULL;
    BYTE payload[48];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x07, 0, 32);
    *(float*)(payload + 4) = 0.0f;
    *(float*)(payload + 8) = 1.0f;
    *(float*)(payload + 0x0C) = 1.0f;
    *(float*)(payload + 0x10) = 1.0f;
    *(float*)(payload + 0x14) = 1.0f;
    *(float*)(payload + 0x18) = 0.0f;
    *(float*)(payload + 0x1C) = 0.0f;

    EffectGroup g;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x10;
    g.particleStride = stride;
    particles = InitTestParticles(g, stride, 1);
    for (int i = 0; i < 4; i++) g.transform[i * 5] = 1.0f;
    SpawnParticle(&g);
    bool pass = true;
    if (g.particles.Count() != 1) pass = false;
    ChanWord* w = (ChanWord*)particles;
    float len = sqrtf(w[P_DW_POS].f * w[P_DW_POS].f +
                      w[P_DW_POS + 1].f * w[P_DW_POS + 1].f +
                      w[P_DW_POS + 2].f * w[P_DW_POS + 2].f);
    if (!Approx(len, 1.0f)) pass = false;
    if (!Approx(ParticleExt(particles, 0)->f, 0.0f)) pass = false;
    return pass;
}

static bool TestDxMathCompat()
{
    D3DXMATRIX ypr, expected, tmp;
    D3DXMatrixRotationYawPitchRoll(&ypr, 0.7f, 0.3f, -0.4f);
    // D3DXMatrixRotationYawPitchRoll = Rz(roll) * Rx(pitch) * Ry(yaw)（行ベクトル規約）
    D3DXMatrixRotationZ(&expected, -0.4f);
    D3DXMatrixRotationX(&tmp, 0.3f);
    D3DXMatrixMultiply(&expected, &expected, &tmp);
    D3DXMatrixRotationY(&tmp, 0.7f);
    D3DXMatrixMultiply(&expected, &expected, &tmp);
    for (int i = 0; i < 16; i++)
        if (!Approx(((float*)&ypr)[i], ((float*)&expected)[i])) return false;

    D3DXMATRIX proj;
    D3DXVECTOR3 eye(3.752995f, -1.49013f, 0.678575f);
    D3DXMatrixPerspectiveFovRH(&proj, 1.0f, 800.0f / 600.0f, 0.125f, 64.0f);
    if (!Approx(proj._11, 1.0f / tanf(0.5f) * (600.0f / 800.0f))) return false; // cot(fov/2)/aspect
    if (!Approx(proj._22, 1.0f / tanf(0.5f))) return false;
    if (!Approx(proj._33, 64.0f / (0.125f - 64.0f))) return false;
    if (!Approx(proj._34, -1.0f)) return false;
    if (!Approx(proj._43, 0.125f * 64.0f / (0.125f - 64.0f))) return false;
    if (!Approx(proj._44, 0.0f)) return false;
    return true;
}

static bool TestGfxNullRendererContracts()
{
    if (GfxIsReady()) return false;
    D3DXMATRIX view, expected, dummy;
    if (!GetEffectViewMatrix(&view)) return false;
    BuildAltanaCamera(&expected, &dummy);
    for (int i = 0; i < 16; i++)
        if (!Approx(((float*)&view)[i], ((float*)&expected)[i])) return false;
    BYTE vtx[16] = {};
    if (GfxDrawPrimitives(GFX_LAYOUT_TEXVERTEX, NULL, vtx, 3, 36,
                          D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST)) return false;
    if (CreateTextureFromDat(NULL, 0, 0) != NULL) return false;
    GfxSetViewProj(&expected, &dummy); // must not crash with NULL renderer
    GfxBeginGroup(); GfxEndGroup();    // must not crash with NULL renderer
    return true;
}

static void RunTest(const char* name, bool (*fn)())
{
    bool ok = fn();
    printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    fflush(stdout);
    if (!ok) g_failures++;
}

int main()
{
#ifdef _DEBUG
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif
    RunTest("test_rec_helpers", TestRecHelpers);
    RunTest("test_eval_keyframe", TestEvalKeyframe);
    RunTest("test_color", TestColor);
    RunTest("test_override_color_helpers", TestOverrideColorHelpers);
    RunTest("test_ring_color_math", TestRingColorMath);
    RunTest("test_ring_command", TestRingCommand);
    RunTest("test_ring_vertices", TestRingVertices);
    RunTest("test_find_chunk_fallback", TestFindChunkFallback);
    RunTest("test_find_texture_chunk_by_id16", TestFindTextureChunkById16);
    RunTest("test_chunk_view_bounds", TestChunkViewBounds);
    RunTest("test_texture_dat_bounds", TestTextureDatBounds);
    RunTest("test_element_setup_bounds", TestElementSetupBounds);
    RunTest("test_element_a_layout", TestElementALayout);
    RunTest("test_element_source_file", TestElementSourceFile);
    RunTest("test_remap_payload", TestRemapPayload);
    RunTest("test_load_group_basic", TestLoadGroupBasic);
    RunTest("test_load_group_malformed", TestLoadGroupMalformed);
    RunTest("test_load_group_ring", TestLoadGroupRing);
    RunTest("test_spawn_channel_init", TestSpawnChannelInit);
    RunTest("test_spawn_cap", TestSpawnCap);
    RunTest("test_spawn_keyframe_bind", TestSpawnKeyframeBind);
    RunTest("test_spawn_0x67", TestSpawn0x67);
    RunTest("test_spawn_0x31", TestSpawn0x31);
    RunTest("test_spawn_0x55", TestSpawn0x55);
    RunTest("test_spawn_anchor_direction", TestSpawnAnchorDirection);
    RunTest("test_spawn_0x06_anchor", TestSpawn0x06Anchor);
    RunTest("test_spawn_child_44_6A", TestSpawnChild44And6A);
    RunTest("test_spawn_child_invalid_channel", TestSpawnChildInvalidChannel);
    RunTest("test_spawn_4F_clamped", TestSpawn4FClamped);
    RunTest("test_update_list3_vector", TestUpdateList3Vector);
    RunTest("test_update_keyframe_field", TestUpdateKeyframeField);
    RunTest("test_update_uv_exp", TestUpdateUvExp);
    RunTest("test_update_lifetime", TestUpdateLifetime);
    RunTest("test_update_expiry_dt", TestUpdateExpiryDt);
    RunTest("test_update_list3_accel", TestUpdateList3Accel);
    RunTest("test_update_texparam_keyframe", TestUpdateTexParamKeyframe);
    RunTest("test_update_child_links", TestUpdateChildLinks);
    RunTest("test_update_matrix_inherit", TestUpdateMatrixInherit);
    RunTest("test_timeline_skip", TestTimelineSkip);
    RunTest("test_group_spawn_and_lifetime", TestGroupSpawnAndLifetime);
    RunTest("test_child_limits", TestChildLimits);
    RunTest("test_child_cleanup", TestChildCleanup);
    RunTest("test_spawn_0x3C_child_update", TestSpawn0x3CChildUpdate);
    RunTest("test_group_update_transform_init", TestGroupUpdateTransformInit);
    RunTest("test_update_effect_frame_timeline", TestUpdateEffectFrameTimeline);
    RunTest("test_timeline_0x3f_group", TestTimeline0x3fGroup);
    RunTest("test_timeline_0x3b_terminates", TestTimeline0x3bTerminates);
    RunTest("test_timeline_0x57_and_0x05", TestTimeline0x57And0x05);
    RunTest("test_transform_table_init", TestTransformTableInit);
    RunTest("test_runtime_external_72", TestRuntimeExternal72);
    RunTest("test_altana_default_context", TestAltanaDefaultContext);
    RunTest("test_altana_camera", TestAltanaCamera);
    RunTest("test_build_particle_matrix", TestBuildParticleMatrix);
    RunTest("test_frame_update_group_copy", TestFrameUpdateGroupCopy);
    RunTest("test_timeline_remaining_time", TestTimelineRemainingTime);
    RunTest("test_timeline_catch_up", TestTimelineCatchUp);
    RunTest("test_resolve_runtime_chunk", TestResolveRuntimeChunk);
    RunTest("test_target_schedule_0x3C", TestTargetSchedule0x3C);
    RunTest("test_element_c_weights", TestElementCWeights);
    RunTest("test_element_c_setup", TestElementCSetup);
    RunTest("test_element_transform_helpers", TestElementTransformHelpers);
    RunTest("test_render_list_sort", TestRenderListSort);
    RunTest("test_render_list_capacity", TestRenderListCapacity);
    RunTest("test_spawn_0x07", TestSpawn0x07);
    RunTest("test_dx_math_compat", TestDxMathCompat);
    RunTest("test_gfx_null_renderer_contracts", TestGfxNullRendererContracts);
    if (g_failures > 0) {
        printf("%d test(s) FAILED\n", g_failures);
        return 1;
    }
    printf("ALL PASS\n");
    return 0;
}
