// Unit tests for pure Palladium channel-effect helpers.
// Built and run by tests/build_tests.bat.

#include "../effect_channel.h"
#include "../effect_elements.h"
#include <math.h>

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
    static const float k[] = {0.0f, 0.0f, 0.5f, 10.0f, 1.0f, 20.0f};

    ChanWord c;
    c.p = k;
    if (!Approx(EvalKeyframe(&c, 0.0f, 0.25f, 1.0f), 5.0f)) return false;
    if (!Approx(EvalKeyframe(&c, 0.25f, 0.5f, 1.0f), 10.0f)) return false;
    if (!Approx(EvalKeyframe(&c, 0.5f, 1.0f, 1.0f), 20.0f)) return false;

    ChanWord c2;
    c2.p = k;
    const float pi = 3.14159265f;
    if (!Approx(EvalKeyframe(&c2, 0.0f, 1.0f, pi), 20.0f * pi)) return false;

    ChanWord c3;
    c3.p = NULL;
    if (EvalKeyframe(&c3, 0.0f, 0.5f, 1.0f) != 0.0f) return false;
    if (EvalKeyframe(NULL, 0.0f, 0.5f, 1.0f) != 0.0f) return false;

    ChanWord c4;
    c4.p = k;
    if (!Approx(EvalKeyframe(&c4, 0.0f, 1.5f, 1.0f), 20.0f)) return false;
    return true;
}

static bool TestColor()
{
    if (PackColorRGBA(1.0f, 0.5f, 0.0f, 1.0f) != 0xFFFF8000u) return false;
    if (PackColorRGBA(-1.0f, 2.0f, 1.5f, -0.5f) != 0x0000FFFFu) return false;
    if (PackColorRGBA(0.0f, 0.0f, 0.0f, 2.0f) != 0xFF000000u) return false;
    if (MulColor255(0xFFFFFFFFu, 0x80808080u) != 0x80808080u) return false;
    if (MulColor255(0xFFFFFFFFu, 0xFFFFFFFFu) != 0xFFFFFFFFu) return false;
    if (MulColor255(0x80402010u, 0x80808080u) != 0x40201008u) return false;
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
    ZeroMemory(&g, sizeof(g));
    BOOL ok = LoadEffectGroup(&g, &file, (int)id);

    bool pass = true;
    if (ok != TRUE) pass = false;
    if (!Approx(g.spawnPeriodSec, 1.0f)) pass = false;
    if (g.spawnCount != 2) pass = false;
    if (!g.flag79) pass = false;
    if (g.extraBytes != 8) pass = false;
    if (g.particleStride != 0x110) pass = false;
    if (!Approx(g.lifetimeSec, 2.0f)) pass = false;
    if (g.particleCap != MAX_GROUP_PARTICLES) pass = false;
    if (g.particles == NULL) pass = false;
    if (g.particleBytes != MAX_GROUP_PARTICLES * 0x110) pass = false;
    if (g.list[1] != g.payloadCopy + (0x94 - 0x90)) pass = false;
    if (g.chunk != chunk) pass = false;
    if (g.file != &file) pass = false;
    if (g.id != id) pass = false;
    if (g.depth != 0) pass = false;
    if (g.groupFlags != 0x01000000u) pass = false;
    if (!Approx(g.anchor[0], 1.5f) || !Approx(g.anchor[1], -2.0f) || !Approx(g.anchor[2], 3.25f)) pass = false;
    if (memcmp(before, dat, total) != 0) pass = false; // source DAT untouched

    FreeGroupData(&g);
    if (g.particles != NULL || g.payloadCopy != NULL) pass = false;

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
    l4[0] = 0x05; l4[1] = 0x01;       // type 5, len 4 -> dying = true
    l4[4] = 0x05; l4[5] = 0x1F;       // type 5, len 124 -> past chunk end

    FFXIFile file;
    file.pdat = dat;
    file.dwSize = total;

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    BOOL ok = LoadEffectGroup(&g, &file, (int)id);

    bool pass = true;
    if (ok != TRUE) pass = false;
    if (!g.list[0] || RecType(g.list[0]) != 0) pass = false; // terminator record
    if (!g.list[1] || RecType(g.list[1]) != 0) pass = false;
    if (g.list[2] != g.payloadCopy) pass = false;
    if (g.list[2] && RecLen(g.list[2]) != 0) pass = false;
    if (!g.dying) pass = false;
    if (g.particles == NULL) pass = false;
    if (g.particleCap != MAX_GROUP_PARTICLES) pass = false;
    if (g.element != NULL) pass = false;
    if (g.childCount != 0) pass = false;

    FreeGroupData(&g);
    file.pdat = NULL; file.dwSize = 0;
    delete[] dat;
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
    BYTE* particles = new BYTE[4 * stride];
    memset(particles, 0xAA, 4 * stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.id = 0x11223344u;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x40;
    g.particleStride = stride;
    g.particleCap = 4;
    g.particleBytes = 4 * stride;
    g.particles = particles;
    for (int i = 0; i < 16; i++) g.transform[i] = (float)(i + 1);

    SpawnParticle(&g);

    bool pass = true;
    if (g.particleCount != 1) pass = false;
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
    for (int i = 0; i < 16; i++)
        if (!Approx(w[P_DW_MATRIX + i].f, (float)(i + 1))) pass = false;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false; // zero anchor -> pos 0

    delete[] particles;
    return pass;
}

static bool TestSpawnCap()
{
    const int stride = PARTICLE_BASE_BYTES;
    BYTE payload[4] = {0, 0, 0, 0}; // terminator only
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.id = 0x55667788u;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;

    SpawnParticle(&g);
    SpawnParticle(&g);

    bool pass = (g.particleCount == 1 && g.spawnCounter == 1);
    delete[] particles;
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
    BYTE* particles = new BYTE[2 * stride];
    ZeroMemory(particles, 2 * stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x40;
    g.particleStride = stride;
    g.particleCap = 2;
    g.particleBytes = 2 * stride;
    g.particles = particles;

    SpawnParticle(&g);

    bool pass = true;
    if (g.particleCount != 1) pass = false;
    if (ParticleExt(particles, ch + 1)->p != (const void*)kf) pass = false;
    delete[] particles;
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

    BYTE payload[64];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x4F, 0, 16);
    *(BYTE**)(payload + 8) = table;
    MakeList2Rec(payload + 16, 0x67, 0, 4);
    // terminator at +20

    const int stride = PARTICLE_BASE_BYTES;
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;
    g.pointTable = table;
    g.lifetimeSec = 2.0f;

    SpawnParticle(&g);

    bool pass = (g.particleCount == 1);
    ChanWord* w = (ChanWord*)particles;
    if (!Approx(w[P_DW_POS].f, -5.0f * 2.0f * 60.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 2].f, 2.0f * 2.0f * 60.0f)) pass = false;
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x40;
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;

    SpawnParticle(&g);

    bool pass = (g.particleCount == 1);
    ChanWord* ext = ParticleExt(particles, ch);
    float v = ext[0].f;
    if (v < 0.0f || v > 4.0f) pass = false;
    if (!Approx(ext[1].f, v) || !Approx(ext[2].f, v)) pass = false;
    ChanWord* w = (ChanWord*)particles;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 2].f, 0.0f)) pass = false;
    if (!Approx(ParticleExt(particles, ch + 3)[0].f, 0.0f)) pass = false;
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;

    SpawnParticle(&g);

    bool pass = (g.particleCount == 1);
    ChanWord* w = (ChanWord*)particles;
    static const BYTE bytes[4] = {0x33, 0x66, 0x99, 0xCC};
    for (int i = 0; i < 4; i++)
        if (!Approx(w[P_DW_TEXCOLOR + i].f, (float)bytes[i] / 255.0f)) pass = false;
    if (!Approx(w[P_DW_TEXPARAM].f, 1.5f)) pass = false;
    if (!Approx(w[P_DW_TEXPARAM + 1].f, 2.5f)) pass = false;
    if (!Approx(w[P_DW_TEXPARAM + 2].f, 3.5f)) pass = false;
    delete[] particles;
    return pass;
}

// Non-zero anchor: pos starts at the anchor, 0x4F offsets are relative to it,
// and 0x08/0x41 compute their direction from (pos - anchor).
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.anchor[0] = 10.0f;
    g.anchor[1] = -2.0f;
    g.anchor[2] = 3.0f;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x40;
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;
    g.pointTable = table;

    SpawnParticle(&g);

    bool pass = (g.particleCount == 1);
    ChanWord* w = (ChanWord*)particles;
    // anchor (10,-2,3) + point (0,5,0)
    if (!Approx(w[P_DW_POS].f, 10.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 3.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 2].f, 3.0f)) pass = false;
    // direction (0,1,0) * 3
    ChanWord* e08 = ParticleExt(particles, 2);
    if (!Approx(e08[0].f, 0.0f) || !Approx(e08[1].f, 3.0f) || !Approx(e08[2].f, 0.0f)) pass = false;
    // direction (0,1,0) * Rand01()*100
    ChanWord* e41 = ParticleExt(particles, 6);
    if (!Approx(e41[0].f, 0.0f) || !Approx(e41[2].f, 0.0f)) pass = false;
    if (e41[1].f <= 0.0f || e41[1].f > 100.0f) pass = false;
    delete[] particles;
    return pass;
}

// 0x06 sphere offset is centered on the group anchor.
static bool TestSpawn0x06Anchor()
{
    BYTE payload[32];
    ZeroMemory(payload, sizeof(payload));
    MakeList2Rec(payload, 0x06, 0, 12);
    *(float*)(payload + 4) = 0.0f; // radius random term
    *(float*)(payload + 8) = 2.0f; // base radius

    const int stride = PARTICLE_BASE_BYTES;
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.anchor[0] = 10.0f;
    g.anchor[1] = -2.0f;
    g.anchor[2] = 3.0f;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;

    SpawnParticle(&g);

    bool pass = (g.particleCount == 1);
    ChanWord* w = (ChanWord*)particles;
    float dx = w[P_DW_POS].f - 10.0f;
    float dy = w[P_DW_POS + 1].f + 2.0f;
    float dz = w[P_DW_POS + 2].f - 3.0f;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    if (!Approx(dist, 2.0f)) pass = false;
    delete[] particles;
    return pass;
}

static void CleanupChildTestGroup(EffectGroup* g)
{
    for (int i = 0; i < g->childCount; i++) {
        if (g->children[i]) {
            FreeGroupData(g->children[i]);
            delete g->children[i];
            g->children[i] = NULL;
        }
    }
    g->childCount = 0;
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
    BYTE* particles = new BYTE[stride];

    bool pass = true;

    // --- 0x44: state copy ---
    {
        ZeroMemory(particles, stride);
        BYTE payload[32];
        ZeroMemory(payload, sizeof(payload));
        MakeList2Rec(payload, 0x44, 1, 16);
        *(BYTE**)(payload + 8) = childChunk;

        EffectGroup g;
        ZeroMemory(&g, sizeof(g));
        g.file = &file;
        g.id = 0x11223344u;
        g.dying = true;
        g.list[1] = payload;
        g.payloadCopy = payload;
        g.payloadSize = sizeof(payload);
        g.extraBytes = 0x20;
        g.particleStride = stride;
        g.particleCap = 1;
        g.particleBytes = stride;
        g.particles = particles;
        for (int i = 0; i < 16; i++) g.transform[i] = 100.0f + (float)i;

        SpawnParticle(&g);

        if (g.particleCount != 1) pass = false;
        if (g.childCount != 1) pass = false;
        EffectGroup* child = g.childCount == 1 ? g.children[0] : NULL;
        if (!child) {
            pass = false;
        } else {
            if (ParticleExt(particles, 1)->p != child) pass = false;
            if (child->dying) pass = false;
            if (!child->hasParticleState) pass = false;
            if (memcmp(child->particleState, particles, PARTICLE_BASE_BYTES) != 0) pass = false;
            for (int i = 0; i < 16; i++)
                if (!Approx(child->transform[i], g.transform[i])) pass = false;
        }
        CleanupChildTestGroup(&g);
    }

    // --- 0x6A: transform only ---
    {
        ZeroMemory(particles, stride);
        BYTE payload[32];
        ZeroMemory(payload, sizeof(payload));
        MakeList2Rec(payload, 0x6A, 1, 16);
        *(BYTE**)(payload + 8) = childChunk;

        EffectGroup g;
        ZeroMemory(&g, sizeof(g));
        g.file = &file;
        g.id = 0x22334455u;
        g.dying = true;
        g.list[1] = payload;
        g.payloadCopy = payload;
        g.payloadSize = sizeof(payload);
        g.extraBytes = 0x20;
        g.particleStride = stride;
        g.particleCap = 1;
        g.particleBytes = stride;
        g.particles = particles;
        for (int i = 0; i < 16; i++) g.transform[i] = 200.0f + (float)i;

        SpawnParticle(&g);

        if (g.particleCount != 1) pass = false;
        if (g.childCount != 1) pass = false;
        EffectGroup* child = g.childCount == 1 ? g.children[0] : NULL;
        if (!child) {
            pass = false;
        } else {
            if (ParticleExt(particles, 1)->p != child) pass = false;
            if (child->dying) pass = false;
            if (child->hasParticleState) pass = false;
            for (int i = 0; i < 16; i++)
                if (!Approx(child->transform[i], g.transform[i])) pass = false;
        }
        CleanupChildTestGroup(&g);
    }

    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.file = &file;
    g.id = 1;
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.extraBytes = 0x20;
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;

    SpawnParticle(&g);

    bool pass = (g.particleCount == 1 && g.childCount == 0);
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.list[1] = payload;
    g.payloadCopy = payload;
    g.payloadSize = sizeof(payload);
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;
    g.pointTable = table;

    SpawnParticle(&g);

    bool pass = (g.particleCount == 1);
    ChanWord* w = (ChanWord*)particles;
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 1].f, 0.0f)) pass = false;
    if (!Approx(w[P_DW_POS + 2].f, 0.0f)) pass = false;
    delete[] particles;
    return pass;
}

// -----------------------------------------------------------------------------
// Task 5: ParticleFrameUpdate (list3 per-frame channel updates)
// -----------------------------------------------------------------------------
// Initialize a hand-built group whose list3 points at `payload` and whose
// particle matrix inherits an identity group transform.
static void InitUpdateGroup(EffectGroup& g, BYTE* payload, int payloadSize,
                            int extraBytes, BYTE* particles, int stride)
{
    ZeroMemory(&g, sizeof(g));
    g.list[2] = payload;
    g.payloadCopy = payload;
    g.payloadSize = payloadSize;
    g.extraBytes = extraBytes;
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;
    for (int i = 0; i < 4; i++) g.transform[i * 5] = 1.0f;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0x20, particles, stride);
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
    // matrix rebuilt from pos/rot/scale: translation x carries pos.x
    if (!Approx(w[P_DW_MATRIX + 12].f, inc)) pass = false;
    if (!Approx(w[P_DW_MATRIX + 15].f, 1.0f)) pass = false;
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0x20, particles, stride);
    g.lifetimeSec = 2.0f;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_AGE].f = 1.0f;
    w[P_DW_RATIO].f = 0.5f;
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
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0x20, particles, stride);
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
    delete[] particles;
    return pass;
}

// age += dt; ratio = clamp(age / lifetimeSec, 0, 1); lifetimeSec <= 0 yields
// ratio 0.0 (AltanaView branch) without dividing by zero.
static bool TestUpdateLifetime()
{
    BYTE payload[4];
    ZeroMemory(payload, sizeof(payload)); // terminator only
    const int stride = PARTICLE_BASE_BYTES;
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0, particles, stride);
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
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0x40, particles, stride);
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
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0x40, particles, stride);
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
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0x20, particles, stride);
    g.lifetimeSec = 2.0f;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_AGE].f = 1.0f;
    w[P_DW_RATIO].f = 0.5f;
    ParticleExt(particles, 6)->p = kf; // cursor at ext[ch+1], ch = 5

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);

    const float expected = (1.0f + 1.0f / 60.0f) / 2.0f;
    bool pass = true;
    for (int i = 0; i < 3; i++)
        if (!Approx(w[P_DW_TEXPARAM + i].f, expected)) pass = false;
    if (!Approx(w[P_DW_TEXCOLOR].f, 0.0f)) pass = false;
    delete[] particles;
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
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0x20, particles, stride);
    g.lifetimeSec = 1.0f;
    g.groupFlags = 0x00800000u; // particle-only matrix

    EffectGroup child, other;
    ZeroMemory(&child, sizeof(child));
    ZeroMemory(&other, sizeof(other));
    g.children[0] = &child;
    g.childCount = 1;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_POS].f = 5.0f;
    w[P_DW_SCALE].f = 1.0f;
    w[P_DW_SCALE + 1].f = 1.0f;
    w[P_DW_SCALE + 2].f = 1.0f;
    ParticleExt(particles, 1)->p = &child;
    ParticleExt(particles, 3)->p = &child;
    ParticleExt(particles, 4)->p = &other;

    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);

    bool pass = true;
    if (memcmp(child.particleState, particles, PARTICLE_BASE_BYTES) != 0) pass = false;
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
    delete[] particles;
    return pass;
}

// BuildParticleMatrix prepends g->transform unless groupFlags has 0x00800000.
static bool TestUpdateMatrixInherit()
{
    BYTE payload[4];
    ZeroMemory(payload, sizeof(payload)); // terminator only
    const int stride = PARTICLE_BASE_BYTES;
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup g;
    InitUpdateGroup(g, payload, sizeof(payload), 0, particles, stride);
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
    if (!Approx(w[P_DW_MATRIX + 12].f, 15.0f)) pass = false;

    g.groupFlags = 0x00800000u; // disable inheritance
    ParticleFrameUpdate(&g, particles, 1.0f / 60.0f);
    if (!Approx(w[P_DW_MATRIX + 12].f, 5.0f)) pass = false;
    delete[] particles;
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
    BYTE* particles = new BYTE[4 * stride + 16];
    ZeroMemory(particles, 4 * stride);
    memset(particles + 4 * stride, 0xCC, 16);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.list[1] = list2;
    g.payloadCopy = list2;
    g.payloadSize = sizeof(list2);
    g.durationSec = 3.0f / 60.0f;
    g.spawnPeriodSec = 1.0f / 60.0f;
    g.spawnCount = 2;
    // spawnBatchCount is left 0: GroupUpdate falls back to spawnCount
    g.lifetimeSec = 1.0f / 60.0f;
    g.extraBytes = 0;
    g.particleStride = stride;
    g.particleCap = 4;
    g.particleBytes = 4 * stride;
    g.particles = particles;

    bool pass = true;
    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 1.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 2) pass = false;
    if (g.particleCount != 0) pass = false; // lifetime 1 frame -> expired/removed
    if (g.dying) pass = false;

    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 2.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 4) pass = false;
    if (g.particleCount != 0) pass = false;
    if (g.dying) pass = false;

    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 3.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 4) pass = false; // duration reached: stop spawning
    if (!g.dying) pass = false;
    if (g.particleCount != 0) pass = false;

    GroupUpdate(&g, dt);
    if (!Approx(g.frameAccum, 4.0f / 60.0f)) pass = false;
    if (g.spawnCounter != 4) pass = false;
    if (!g.dying) pass = false;
    if (g.particleCount != 0) pass = false;
    if (g.particleCap != 4 || g.particleBytes != 4 * stride) pass = false;
    if (g.spawnBatchCount != 2) pass = false;
    for (int i = 0; i < 4 * stride; i++)
        if (particles[i] != 0) { pass = false; break; }
    for (int i = 0; i < 16; i++)
        if (particles[4 * stride + i] != 0xCC) { pass = false; break; }
    delete[] particles;
    return pass;
}

static bool TestChildLimits()
{
    BYTE dummy[16];
    ZeroMemory(dummy, sizeof(dummy));

    EffectGroup parent;
    ZeroMemory(&parent, sizeof(parent));
    parent.chunk = dummy;
    parent.depth = 8;
    if (CreateChildGroupFromChunk(&parent, dummy) != NULL) return false;
    if (parent.childCount != 0) return false;

    ZeroMemory(&parent, sizeof(parent));
    parent.chunk = dummy;
    parent.depth = 0;
    parent.childCount = MAX_EFFECT_CHILDREN;
    if (CreateChildGroupFromChunk(&parent, dummy) != NULL) return false;
    if (parent.childCount != MAX_EFFECT_CHILDREN) return false;
    return true;
}

static bool TestChildCleanup()
{
    const float dt = 1.0f / 60.0f;
    const int stride = PARTICLE_BASE_BYTES + 0x20;
    BYTE* particles = new BYTE[stride];
    ZeroMemory(particles, stride);

    EffectGroup* child = new EffectGroup();
    ZeroMemory(child, sizeof(EffectGroup));
    child->dying = true;
    child->particleCount = 0;
    child->durationSec = 10.0f;
    child->lifetimeSec = 10.0f;

    BYTE list2[32];
    ZeroMemory(list2, sizeof(list2));
    MakeList2Rec(list2, 0x3C, 0, 16);
    *(EffectGroup**)(list2 + 8) = child;

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.list[1] = list2;
    g.payloadCopy = list2;
    g.payloadSize = sizeof(list2);
    g.extraBytes = 0x20;
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = particles;
    g.particleCount = 1;
    g.lifetimeSec = 10.0f;
    g.durationSec = 10.0f;
    g.dying = true; // skip spawning; keep the hand-placed particle
    g.children[0] = child;
    g.childCount = 1;

    ChanWord* w = (ChanWord*)particles;
    w[P_DW_SCALE].f = w[P_DW_SCALE + 1].f = w[P_DW_SCALE + 2].f = 1.0f;
    ChanWord* ext = ParticleExt(particles, 0);
    ext[0].p = child;
    ext[3].p = &g; // sentinel pointer that must not be cleared
    ext[5].p = child;

    GroupUpdate(&g, dt);

    bool pass = true;
    if (g.childCount != 0) pass = false;
    if (g.children[0] != NULL) pass = false;
    if (g.particleCount != 1) pass = false;
    if (ext[0].p != NULL) pass = false;
    if (ext[3].p != &g) pass = false;
    if (ext[5].p != NULL) pass = false;
    if (*(EffectGroup**)(list2 + 8) != NULL) pass = false;
    delete[] particles;
    return pass;
}

// list2 0x3C: after copying the parent particle state to the child group the
// child's spawn batch runs and each spawned particle receives a frame update
// (AltanaView FUN_0040e600 / FUN_0040e650 tail).
static bool TestSpawn0x3CChildUpdate()
{
    EffectGroup child;
    ZeroMemory(&child, sizeof(child));
    const int stride = PARTICLE_BASE_BYTES;
    child.particles = new BYTE[4 * stride];
    ZeroMemory(child.particles, 4 * stride);
    child.particleStride = stride;
    child.particleCap = 4;
    child.particleBytes = 4 * stride;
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

    BYTE* pparticles = new BYTE[stride];
    ZeroMemory(pparticles, stride);

    EffectGroup g;
    ZeroMemory(&g, sizeof(g));
    g.id = 0x11223344u;
    g.list[1] = parentList2;
    g.payloadCopy = parentList2;
    g.payloadSize = sizeof(parentList2);
    g.particleStride = stride;
    g.particleCap = 1;
    g.particleBytes = stride;
    g.particles = pparticles;
    g.lifetimeSec = 1.0f;
    g.durationSec = 1.0f;
    g.transform[0] = g.transform[5] = g.transform[10] = g.transform[15] = 1.0f;
    g.transform[12] = 7.0f; // parent translation x=7

    SpawnParticle(&g);

    bool pass = true;
    if (g.particleCount != 1) pass = false;
    if (!child.hasParticleState) pass = false;
    if (memcmp(child.particleState, pparticles, PARTICLE_BASE_BYTES) != 0) pass = false;
    if (child.particleCount != 2) pass = false;
    if (child.spawnCounter != 2) pass = false;
    if (!Approx(child.transform[12], 7.0f)) pass = false;
    for (int i = 0; i < child.particleCount; i++) {
        BYTE* cp = child.particles + i * stride;
        ChanWord* cw = (ChanWord*)cp;
        if (cw[P_DW_GROUP].p != &child) pass = false;
        if (!Approx(cw[P_DW_AGE].f, 1.0f / 60.0f)) pass = false;
        if (!Approx(cw[P_DW_MATRIX + 12].f, 7.0f)) pass = false;
    }
    delete[] pparticles;
    delete[] child.particles;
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
        ZeroMemory(&g, sizeof(g));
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
        ZeroMemory(&g, sizeof(g));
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
        ZeroMemory(&g, sizeof(g));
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
        ZeroMemory(&child, sizeof(child));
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
    ZeroMemory(&e, sizeof(e));
    e.mainChunk = chunk;
    e.timeline = timeline;
    e.eventTime = 0;
    e.frame = 10;
    e.file = &file;

    BOOL ok = UpdateEffectFrame(&e);

    bool pass = true;
    if (ok != TRUE) pass = false;
    if (e.groupCount != 1) pass = false;
    EffectGroup* g = e.groupCount == 1 ? e.groups[0] : NULL;
    if (!g) {
        pass = false;
    } else {
        if (g->spawnCounter != 1) pass = false;
        if (g->particleCount != 1) pass = false;
        if (g->dying) pass = false;
        // catch-up 10/60 + one frame update 1/60
        if (!Approx(g->frameAccum, 11.0f / 60.0f)) pass = false;
    }
    // 0 + delta(0x3D)=5 + delta(0x69)=100; skipped block deltas not applied
    if (e.eventTime != 105) pass = false;
    if (e.timeline != r5) pass = false;
    if (*e.timeline != 0) pass = false;
    if (e.frame != 11) pass = false;

    FreeEffect(&e);
    file.pdat = NULL;
    file.dwSize = 0;
    delete[] dat;
    return pass;
}

static void RunTest(const char* name, bool (*fn)())
{
    bool ok = fn();
    printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) g_failures++;
}

int main()
{
    RunTest("test_rec_helpers", TestRecHelpers);
    RunTest("test_eval_keyframe", TestEvalKeyframe);
    RunTest("test_color", TestColor);
    RunTest("test_override_color_helpers", TestOverrideColorHelpers);
    RunTest("test_find_chunk_fallback", TestFindChunkFallback);
    RunTest("test_element_source_file", TestElementSourceFile);
    RunTest("test_remap_payload", TestRemapPayload);
    RunTest("test_load_group_basic", TestLoadGroupBasic);
    RunTest("test_load_group_malformed", TestLoadGroupMalformed);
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
    if (g_failures > 0) {
        printf("%d test(s) FAILED\n", g_failures);
        return 1;
    }
    printf("ALL PASS\n");
    return 0;
}
