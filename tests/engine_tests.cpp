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
    if (g_failures > 0) {
        printf("%d test(s) FAILED\n", g_failures);
        return 1;
    }
    printf("ALL PASS\n");
    return 0;
}
