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
    if (!Approx(w[P_DW_POS].f, 0.0f)) pass = false; // zero-initialized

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
    RunTest("test_find_chunk_fallback", TestFindChunkFallback);
    RunTest("test_element_source_file", TestElementSourceFile);
    RunTest("test_remap_payload", TestRemapPayload);
    RunTest("test_load_group_basic", TestLoadGroupBasic);
    RunTest("test_load_group_malformed", TestLoadGroupMalformed);
    RunTest("test_spawn_channel_init", TestSpawnChannelInit);
    RunTest("test_spawn_cap", TestSpawnCap);
    RunTest("test_spawn_keyframe_bind", TestSpawnKeyframeBind);
    RunTest("test_spawn_0x67", TestSpawn0x67);
    if (g_failures > 0) {
        printf("%d test(s) FAILED\n", g_failures);
        return 1;
    }
    printf("ALL PASS\n");
    return 0;
}
