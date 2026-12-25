#include "effect_channel.h"
#include <math.h>

// AltanaView FUN_0040f820. The keyframe chunk is a sequence of (time, value)
// float pairs starting at chunk+0x10. cursor->p holds that base pointer.
// Pair 0 is a base/dummy pair: the first effective key is pair 1 at +8.
// The first interval interpolates from the current destination value at
// oldRatio to pair 1; later intervals interpolate between consecutive keys.
// Values are multiplied by factor (pi for rotation channels).
void EvalKeyframe(ChanWord* cursor, float* dest, float oldRatio,
                  float newRatio, float factor)
{
    if (!cursor || !cursor->p || !dest) return;
    if (oldRatio == newRatio) return;

    const float* q = (const float*)cursor->p;
    float curVal = *dest;
    float prevTime = oldRatio;
    float nextTime = q[2];              // pair 1 time (base + 8)
    float nextVal = factor * q[3];      // pair 1 value (base + 0xc)
    if (newRatio > nextTime) {
        do {
            curVal = nextVal;
            prevTime = nextTime;
            nextTime = q[4];            // following pair time
            nextVal = factor * q[5];    // following pair value
            q += 2;                     // cursor now points at previous key pair
        } while (newRatio > nextTime);
        cursor->p = q;
    }
    float denom = nextTime - prevTime;
    if (denom == 0.0f) {
        *dest = nextVal;
    } else {
        *dest = ((newRatio - prevTime) * (nextVal - curVal)) / denom + curVal;
    }
}

static float Clamp01(float v)
{
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static DWORD PackComponent(float v)
{
    return (DWORD)(Clamp01(v) * 255.0f + 0.5f);
}

DWORD PackColorRGBA(float r, float g, float b, float a)
{
    return (PackComponent(a) << 24) |
           (PackComponent(r) << 16) |
           (PackComponent(g) << 8)  |
            PackComponent(b);
}

static DWORD MulComponent(DWORD a, DWORD b)
{
    // AltanaView FUN_00401f70: saturated (a*b)>>7, 0x80 is identity.
    DWORD prod = a * b;
    return (prod < 0x7f80u) ? (prod >> 7) : 0xffu;
}

DWORD MulColor255(DWORD color, DWORD mul)
{
    return (MulComponent((color >> 24) & 0xff, (mul >> 24) & 0xff) << 24) |
           (MulComponent((color >> 16) & 0xff, (mul >> 16) & 0xff) << 16) |
           (MulComponent((color >> 8)  & 0xff, (mul >> 8)  & 0xff) << 8)  |
            MulComponent(color & 0xff, mul & 0xff);
}

DWORD PackOverrideColorRGBA(const float texColor[4], float particleAlpha)
{
    if (!texColor) return 0;
    float a = 2.0f * texColor[3] * particleAlpha;
    return (PackComponent(a) << 24) |
           (PackComponent(texColor[0]) << 16) |
           (PackComponent(texColor[1]) << 8)  |
            PackComponent(texColor[2]);
}

DWORD ApplyOverrideColor(DWORD vertexColor, DWORD overrideColor)
{
    DWORD va = (vertexColor >> 24) & 0xff;
    DWORD oa = (overrideColor >> 24) & 0xff;
    DWORD prod = va * oa; // max 255*255 = 65025
    DWORD a = (prod < 0x7f80u) ? (prod >> 7) : 0xffu;
    return (overrideColor & 0x00ffffffu) | (a << 24);
}

void OverrideUvFromNormal(float nx, float ny, float nz, float* outU, float* outV)
{
    float len2 = nx * nx + ny * ny + nz * nz;
    if (len2 > 1.1754944e-38f) {
        float inv = 1.0f / sqrtf(len2);
        nx *= inv;
        ny *= inv;
        nz *= inv;
    } else {
        nx = ny = nz = 0.0f;
    }
    if (outU) *outU = 2.0f * nx * nz + 0.5f;
    if (outV) *outV = 2.0f * ny * nz + 0.5f;
}

BYTE* RemapPayloadOffset(BYTE* payloadCopy, DWORD payloadSize, DWORD chunkOffset)
{
    if (!payloadCopy) return NULL;
    if (chunkOffset < 0x90) return NULL;
    DWORD rel = chunkOffset - 0x90;
    // a list pointer must leave room for at least a 4-byte record header
    if (rel > payloadSize || payloadSize - rel < 4) return NULL;
    return payloadCopy + rel;
}

bool AdvanceRecord(const BYTE** rec, const BYTE* listStart, const BYTE* listEnd)
{
    if (!rec || !*rec || !listStart || !listEnd) return false;
    const BYTE* p = *rec;
    if (p < listStart || p + 4 > listEnd) return false;
    int len = RecLen(p);
    if (len <= 0) return false;
    if (p + len > listEnd) return false;
    *rec = p + len;
    return true;
}

// Timeline record length: rec[1] is interpreted as a signed byte count of
// DWORDs (design §5.9). AltanaView FUN_004103d0 masks the low 5 bits of
// rec[1]; valid timeline records have zero upper bits so both agree.
BYTE* TimelineNext(BYTE* rec)
{
    if (!rec) return NULL;
    return rec + (signed char)rec[1] * 4;
}

// Advance from rec (inclusive) until the record whose op == op is found and
// return the record after it. Stops at the op==0 terminator, which is
// returned as-is when op is not found.
BYTE* TimelineSkipToAfter(BYTE* rec, int op)
{
    if (!rec) return NULL;
    while (rec[0] != 0) {
        if (rec[0] == op) return TimelineNext(rec);
        BYTE* next = TimelineNext(rec);
        if (!next || next <= rec) return rec; // malformed length: stop safely
        rec = next;
    }
    return rec;
}

// Advance from rec until the op==0 terminator and return it.
BYTE* TimelineSkipToEnd(BYTE* rec)
{
    if (!rec) return NULL;
    while (rec[0] != 0) {
        BYTE* next = TimelineNext(rec);
        if (!next || next <= rec) return rec; // malformed length: stop safely
        rec = next;
    }
    return rec;
}
