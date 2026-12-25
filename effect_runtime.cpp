#include "palladium.h"
#include "sound.h"
#include "effect_elements.h"
#include "effect_channel.h"
#include <math.h>

// =============================================================================
// Channel-based particle spawning (design §5.5, AltanaView FUN_0040e650)
// =============================================================================
// Particle fixed fields (DWORD indices) are accessed through ChanWord so that
// float and pointer slots share the same 4-byte layout; the extension area
// starts at DWORD 0x42 (byte 0x108) and is indexed by RecChannel() offsets.

static float* PF(BYTE* p, int dw)
{
    return &((ChanWord*)p)[dw].f;
}

static bool RecHasField(const BYTE* rec, int len, int off, int size)
{
    return rec != NULL && off >= 0 && size >= 0 && off + size <= len;
}

static float FieldF(const BYTE* rec, int len, int off, float def)
{
    return RecHasField(rec, len, off, 4) ? *(const float*)(rec + off) : def;
}

static int ParticleStrideOf(const EffectGroup* g)
{
    if (!g) return PARTICLE_BASE_BYTES;
    int stride = g->particleStride;
    if (stride < PARTICLE_BASE_BYTES)
        stride = PARTICLE_BASE_BYTES + (g->extraBytes > 0 ? g->extraBytes : 0);
    return stride;
}

// true when ext[ch .. ch+dwords-1] fits inside the particle record
static bool ChanOk(int stride, int ch, int dwords)
{
    if (ch < 0 || dwords < 0) return false;
    long long bytes = (long long)PARTICLE_BASE_BYTES + (long long)(ch + dwords) * 4;
    return bytes <= stride;
}

// Copy the parent particle's fixed state block (DWORDs 0..0x41, 0x108 bytes)
// into a child group (list2 0x44 / 0x3C and list3 0x25).
// AltanaView FUN_0040e650 copies these 0x42 DWORDs to group+0xa0; Palladium
// stores them in EffectGroup::particleState and also mirrors the 4x4 matrix
// into transform (Palladium has no follow-target pointer to track the parent
// particle, so the child uses the copied matrix as its initial transform).
static void CopyParticleStateToGroup(EffectGroup* child, BYTE* particle)
{
    if (!child || !particle) return;
    memcpy(child->particleState, particle, PARTICLE_BASE_BYTES);
    child->hasParticleState = true;
    memcpy(child->transform, &((ChanWord*)particle)[P_DW_MATRIX], 16 * sizeof(float));
}

// Initialize/synchronize a child group's transform from its parent transform.
// AltanaView FUN_0040f8b0 builds the child matrix (group+0x60) from the parent
// particle state and the parent anchor; Task 4's interface receives the
// already-built parent transform, so it is copied here. Unlike 0x44 this does
// not copy the parent particle state block (hasParticleState stays false).
void SyncChildTransform(EffectGroup* child, const float parentTransform[16])
{
    if (!child || !parentTransform) return;
    memcpy(child->transform, parentTransform, 16 * sizeof(float));
}

static bool List2Range(const EffectGroup* g, const BYTE** start, const BYTE** end)
{
    if (!g || !g->payloadCopy || !g->list[1]) return false;
    *start = g->list[1];
    *end = g->payloadCopy + g->payloadSize;
    return *start + 4 <= *end;
}

static bool List2HasType(const EffectGroup* g, int wanted)
{
    const BYTE* start = NULL;
    const BYTE* end = NULL;
    if (!List2Range(g, &start, &end)) return false;
    const BYTE* rec = start;
    while (rec + 4 <= end && RecType(rec) != 0) {
        int len = RecLen(rec);
        if (len <= 0 || rec + len > end) break;
        if (RecType(rec) == wanted) return true;
        const BYTE* next = rec;
        if (!AdvanceRecord(&next, start, end)) break;
        rec = next;
    }
    return false;
}

// Legacy list2 0x07 speed: last 0x08 rec+4 plus a random fraction of the
// last 0x41 rec+4 (same combination as the pre-Task-3 runtime).
static float LegacySpawnSpeed(const EffectGroup* g)
{
    const BYTE* start = NULL;
    const BYTE* end = NULL;
    if (!List2Range(g, &start, &end)) return 0.0f;
    const BYTE* last08 = NULL; int len08 = 0;
    const BYTE* last41 = NULL; int len41 = 0;
    const BYTE* rec = start;
    while (rec + 4 <= end && RecType(rec) != 0) {
        int len = RecLen(rec);
        if (len <= 0 || rec + len > end) break;
        if (RecType(rec) == 0x08) { last08 = rec; len08 = len; }
        else if (RecType(rec) == 0x41) { last41 = rec; len41 = len; }
        const BYTE* next = rec;
        if (!AdvanceRecord(&next, start, end)) break;
        rec = next;
    }
    float speed = 0.0f;
    if (last08 && RecHasField(last08, len08, 4, 4)) speed = *(const float*)(last08 + 4);
    if (last41 && RecHasField(last41, len41, 4, 4))
        speed += Rand01() * *(const float*)(last41 + 4);
    return speed;
}

static bool DirectionFromAnchor(const EffectGroup* g, BYTE* p, float out[3])
{
    const float* pos = PF(p, P_DW_POS);
    float dx = pos[0] - g->anchor[0];
    float dy = pos[1] - g->anchor[1];
    float dz = pos[2] - g->anchor[2];
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len <= 0.0f) return false;
    out[0] = dx / len;
    out[1] = dy / len;
    out[2] = dz / len;
    return true;
}

static void NormalizeVec3(float v[3])
{
    float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 0.0f) {
        float inv = 1.0f / len;
        v[0] *= inv;
        v[1] *= inv;
        v[2] *= inv;
    } else {
        v[0] = v[1] = v[2] = 0.0f;
    }
}

static void LogSpawnUnhandled(const EffectGroup* g, int type)
{
    static bool logged[256];
    if (type < 0 || type >= 256 || logged[type]) return;
    logged[type] = true;
    const char* name = (g && g->chunk) ? (const char*)g->chunk : "????";
    LogAppend("%4.4s:[2] type%02X unhandled in spawn\r\n", name, type);
}

static void ApplySpawnRecord(EffectGroup* g, BYTE* p, int stride,
                             const BYTE* rec, int len,
                             bool has07, float legacySpeed)
{
    int type = RecType(rec);
    int ch = RecChannel(rec);
    ChanWord* ext = ParticleExt(p, ch);
    float* pos = PF(p, P_DW_POS);
    float* rot = PF(p, P_DW_ROT);
    float* scl = PF(p, P_DW_SCALE);
    float* col = PF(p, P_DW_COLOR);

    // Keyframe bind: ext[ch+1] holds the keyframe cursor (design §5.5).
    if ((type >= 0x21 && type <= 0x2F) || (type >= 0x33 && type <= 0x36) ||
        (type >= 0x59 && type <= 0x5B)) {
        if (ChanOk(stride, ch + 1, 1) && RecHasField(rec, len, 8, 4))
            ParticleExt(p, ch + 1)->p = *(const void**)(rec + 8);
        return;
    }

    switch (type) {
    case 0x02:
    case 0x0B:
    case 0x12:
        if (ChanOk(stride, ch, 3)) {
            ext[0].f = FieldF(rec, len, 4, 0.0f);
            ext[1].f = FieldF(rec, len, 8, 0.0f);
            ext[2].f = FieldF(rec, len, 12, 0.0f);
        }
        break;

    case 0x03:
    case 0x0C:
    case 0x13:
        // AltanaView adds a uniform [-rec, +rec] random value per component
        // (the channel starts zeroed, so this also serves as initialization)
        if (ChanOk(stride, ch, 3)) {
            for (int i = 0; i < 3; i++) {
                if (!RecHasField(rec, len, 4 + i * 4, 4)) continue;
                float amp = *(const float*)(rec + 4 + i * 4);
                ext[i].f += (Rand01() * 2.0f - 1.0f) * amp;
            }
        }
        break;

    case 0x06: {
        // random offset on a sphere: radius in [rec+8, rec+8 + rec+4],
        // rotated by random yaw/pitch/roll (pre-Task-3 formula)
        if (!RecHasField(rec, len, 4, 8)) break;
        float radius = *(const float*)(rec + 8) + Rand01() * *(const float*)(rec + 4);
        float roll   = Rand01() * 6.283185f;
        float pitch  = Rand01() * 6.283185f;
        float yaw    = Rand01() * 6.283185f;
        D3DXMATRIX rm;
        D3DXMatrixRotationYawPitchRoll(&rm, yaw, pitch, roll);
        D3DXVECTOR3 unit(radius, 0.0f, 0.0f);
        D3DXVECTOR3 v;
        D3DXVec3TransformCoord(&v, &unit, &rm);
        pos[0] += v.x;
        pos[1] += v.y;
        pos[2] += v.z;
        break;
    }

    case 0x07: {
        // random direction scaled per axis, advance pos over the lifetime and
        // subtract the per-frame velocity (pre-Task-3 formula, channel layout)
        if (!RecHasField(rec, len, 0x0C, 12)) break;
        float roll  = Rand01() * 6.283185f;
        float pitch = Rand01() * 6.283185f;
        float yaw   = Rand01() * 6.283185f;
        D3DXMATRIX rm;
        D3DXMatrixRotationYawPitchRoll(&rm, yaw, pitch, roll);
        D3DXVECTOR3 unit(1.0f, 0.0f, 0.0f);
        D3DXVECTOR3 dir;
        D3DXVec3TransformCoord(&dir, &unit, &rm);
        float d[3] = {
            dir.x * *(const float*)(rec + 0x0C),
            dir.y * *(const float*)(rec + 0x10),
            dir.z * *(const float*)(rec + 0x14)
        };
        NormalizeVec3(d);
        float dist = (g->lifetimeSec * 60.0f + 1.0f) * legacySpeed;
        pos[0] += d[0] * dist;
        pos[1] += d[1] * dist;
        pos[2] += d[2] * dist;
        if (ChanOk(stride, ch, 3)) {
            ext[0].f -= d[0] * legacySpeed;
            ext[1].f -= d[1] * legacySpeed;
            ext[2].f -= d[2] * legacySpeed;
        }
        break;
    }

    case 0x08:
    case 0x41: {
        // velocity along the anchor->spawn-position direction, accumulated in
        // the record's channel vector (pre-Task-3 dpos, AltanaView ext = pfVar14).
        // With a 0x07 record present the legacy path applies the speed there.
        if (has07) break;
        if (!RecHasField(rec, len, 4, 4)) break;
        float amount = *(const float*)(rec + 4);
        if (type == 0x41) amount *= Rand01();
        float dir[3];
        if (!DirectionFromAnchor(g, p, dir)) break;
        if (ChanOk(stride, ch, 3)) {
            ext[0].f += dir[0] * amount;
            ext[1].f += dir[1] * amount;
            ext[2].f += dir[2] * amount;
        }
        break;
    }

    case 0x09:
        if (RecHasField(rec, len, 4, 12)) {
            rot[0] = *(const float*)(rec + 4);
            rot[1] = *(const float*)(rec + 8);
            rot[2] = *(const float*)(rec + 12);
        }
        break;

    case 0x0A:
        if (RecHasField(rec, len, 4, 12)) {
            for (int i = 0; i < 3; i++) {
                float amp = *(const float*)(rec + 4 + i * 4);
                rot[i] += (Rand01() * 2.0f - 1.0f) * amp;
            }
        }
        break;

    case 0x0F:
        if (RecHasField(rec, len, 4, 12)) {
            scl[0] = *(const float*)(rec + 4);
            scl[1] = *(const float*)(rec + 8);
            scl[2] = *(const float*)(rec + 12);
        }
        break;

    case 0x10:
        if (RecHasField(rec, len, 4, 12)) {
            for (int i = 0; i < 3; i++) {
                float amp = *(const float*)(rec + 4 + i * 4);
                scl[i] += Rand01() * amp;
            }
        }
        break;

    case 0x11:
        if (RecHasField(rec, len, 4, 4)) {
            float rv = Rand01() * *(const float*)(rec + 4);
            scl[0] += rv;
            scl[1] += rv;
            scl[2] += rv;
        }
        break;

    case 0x16:
        if (RecHasField(rec, len, 4, 4)) {
            for (int i = 0; i < 4; i++)
                col[i] = (float)rec[4 + i] / 255.0f;
        }
        break;

    case 0x17:
        if (RecHasField(rec, len, 4, 4)) {
            for (int i = 0; i < 4; i++)
                col[i] += Rand01() * ((float)rec[4 + i] / 255.0f);
        }
        break;

    case 0x18:
        if (RecHasField(rec, len, 4, 4)) {
            float rv = Rand01() * ((float)rec[4] / 255.0f);
            col[0] += rv;
            col[1] += rv;
            col[2] += rv;
        }
        break;

    case 0x1F: {
        // spiral placement (AltanaView formula ported by the pre-Task-3 runtime)
        float f1  = FieldF(rec, len, 4, 0.0f);
        float f2  = FieldF(rec, len, 8, 0.0f);
        float f6  = FieldF(rec, len, 0x0C, 0.0f);
        float f2b = FieldF(rec, len, 0x14, 0.0f);
        float f3  = FieldF(rec, len, 0x20, 0.0f);
        float f4  = FieldF(rec, len, 0x24, 0.0f);
        int div = RecHasField(rec, len, 0x2C, 4) ? *(const int*)(rec + 0x2C) : 0;
        float rad = Rand01() * f1 + f2;
        float denom = (float)(div + 1);
        float ang = (denom != 0.0f)
            ? ((float)g->spawnCounter * 6.283185f) / denom
            : 0.0f;
        float rnd = Rand01() * f4;
        pos[0] += cosf(ang) * f6 * rad;
        pos[1] += rnd + f3;
        pos[2] += sinf(ang) * f2b * rad;
        break;
    }

    case 0x31:
        // AltanaView FUN_0040e650 (@0x40e650, type 0x31 branch) adds a uniform
        // random amount to pfVar14 = (float*)(particle + (RecChannel+0x42)*4),
        // i.e. the channel vector ext[ch..ch+2]; list3 0x02 later adds that
        // channel vector to pos each frame. Design §5.5 says "pos に加算", but
        // the REA-verified AltanaView behavior (channel write) is kept here.
        if (ChanOk(stride, ch, 3) && RecHasField(rec, len, 4, 4)) {
            float rv = Rand01() * *(const float*)(rec + 4);
            ext[0].f += rv;
            ext[1].f += rv;
            ext[2].f += rv;
        }
        break;

    case 0x3B: {
        // (spawnCounter + 1) * rec added to rotation, with +pi per axis
        if (RecHasField(rec, len, 4, 12)) {
            float f = (float)(g->spawnCounter + 1);
            rot[0] += f * *(const float*)(rec + 4) + 3.1415927f;
            rot[1] += f * *(const float*)(rec + 8) + 3.1415927f;
            rot[2] += f * *(const float*)(rec + 12) + 3.1415927f;
        }
        break;
    }

    case 0x3C: {
        // Child group created at load (rec+8 holds the EffectGroup pointer).
        // AltanaView FUN_0040e650 copies the particle state to child+0xa0 and
        // then calls FUN_0040e600(child, dt) to run the child's spawn batch.
        // Only the state copy is performed here; the "更新を実行"
        // (FUN_0040e600) half is explicitly deferred to Task 6, where
        // GroupUpdate implements child-group updates and lifecycle.
        if (RecHasField(rec, len, 8, 4)) {
            EffectGroup* child = *(EffectGroup**)(rec + 8);
            if (child) CopyParticleStateToGroup(child, p);
        }
        break;
    }

    case 0x44:
    case 0x53:
    case 0x6A: {
        // Validate the channel first: the child pointer is stored in ext[ch+0]
        // and must not be created when the channel does not fit the record.
        if (!ChanOk(stride, ch, 1)) break;
        BYTE* childChunkPtr = RecHasField(rec, len, 8, 4) ? *(BYTE**)(rec + 8) : NULL;
        EffectGroup* child = childChunkPtr ? CreateChildGroupFromChunk(g, childChunkPtr) : NULL;
        ext[0].p = child;
        if (child) {
            if (type == 0x44)
                CopyParticleStateToGroup(child, p);   // full state block copy
            else
                SyncChildTransform(child, g->transform); // transform init only
        }
        break;
    }

    case 0x45:
    case 0x47:
    case 0x49:
        // follow-target records: the standalone target pointer is always NULL
        break;

    case 0x4F: {
        BYTE* tbl = RecHasField(rec, len, 8, 4) ? *(BYTE**)(rec + 8) : NULL;
        if (!tbl) tbl = (BYTE*)g->pointTable;
        if (!tbl) break;
        // Clamp reads against the point-table chunk size (DAT chunk header
        // bits 7..25 hold size/16, same convention as EffectGroup chunks).
        DWORD tblSize = (((*(const DWORD*)(tbl + 4)) >> 7) & 0x7ffff) * 16;
        if (tblSize <= 0x20) break;
        DWORD count = *(const DWORD*)(tbl + 0x10);
        DWORD maxCount = (tblSize - 0x20) / 0x10; // entries from +0x20, 16-byte stride
        if (count > maxCount) count = maxCount;
        if (count == 0) break;
        DWORD idx = ((DWORD)g->spawnCounter) % count;
        const float* pt = (const float*)(tbl + (idx + 2) * 0x10);
        pos[0] += pt[0];
        pos[1] += pt[1];
        pos[2] += pt[2];
        break;
    }

    case 0x55: {
        // AltanaView FUN_0040e650 reads the 4 RGBA bytes at rec+0x20..0x23
        // into P_DW_TEXCOLOR[0..3] (design §5.5 lists rec+0x21..0x23; the
        // first channel is at +0x20) and TEXPARAM[0..2] from rec+4/+8/+12.
        float* tc = PF(p, P_DW_TEXCOLOR);
        float* tp = PF(p, P_DW_TEXPARAM);
        if (RecHasField(rec, len, 0x20, 4)) {
            for (int i = 0; i < 4; i++)
                tc[i] = (float)rec[0x20 + i] / 255.0f;
        }
        if (RecHasField(rec, len, 4, 12)) {
            tp[0] = *(const float*)(rec + 4);
            tp[1] = *(const float*)(rec + 8);
            tp[2] = *(const float*)(rec + 12);
        }
        break;
    }

    case 0x67: {
        float lifeFrames = g->lifetimeSec * 60.0f;
        pos[0] = -pos[0] * lifeFrames;
        pos[1] = -pos[1] * lifeFrames;
        pos[2] = -pos[2] * lifeFrames;
        break;
    }

    // handled during group load (design §5.4); nothing to do per particle
    case 0x01:
    case 0x1E:
    case 0x30:
    case 0x3A:
    case 0x72:
        break;

    default:
        LogSpawnUnhandled(g, type);
        break;
    }
}

void SpawnParticle(EffectGroup* g)
{
    if (!g || !g->particles) return;
    if (g->particleCount >= g->particleCap) {
        static bool loggedFull = false;
        if (!loggedFull) {
            loggedFull = true;
            const char* name = g->chunk ? (const char*)g->chunk : "????";
            LogAppend("%4.4s: particle cap (%d) reached, spawn skipped\r\n",
                      name, g->particleCap);
        }
        return;
    }

    int stride = ParticleStrideOf(g);
    BYTE* p = g->particles + g->particleCount * stride;
    ZeroMemory(p, stride);

    ChanWord* w = (ChanWord*)p;
    w[P_DW_SCALE].f     = 1.0f;
    w[P_DW_SCALE + 1].f = 1.0f;
    w[P_DW_SCALE + 2].f = 1.0f;
    memcpy(&w[P_DW_MATRIX], g->transform, 16 * sizeof(float));
    w[P_DW_GROUP].p     = g;
    w[P_DW_GROUPID].u   = g->id;
    // Legacy spawn parity: the pre-Task-3 runtime initialized pos from the
    // type1 anchor (rec+0x14..0x1C, stored in g->anchor) before processing
    // list2. All list2 position offsets (0x06/0x07/0x1F/0x4F/0x67) and the
    // anchor-relative 0x08/0x41 direction are computed from this base.
    w[P_DW_POS].f       = g->anchor[0];
    w[P_DW_POS + 1].f   = g->anchor[1];
    w[P_DW_POS + 2].f   = g->anchor[2];

    bool has07 = List2HasType(g, 0x07);
    float legacySpeed = has07 ? LegacySpawnSpeed(g) : 0.0f;

    const BYTE* start = NULL;
    const BYTE* end = NULL;
    if (List2Range(g, &start, &end)) {
        const BYTE* rec = start;
        while (rec + 4 <= end && RecType(rec) != 0) {
            int len = RecLen(rec);
            if (len <= 0 || rec + len > end) break;
            ApplySpawnRecord(g, p, stride, rec, len, has07, legacySpeed);
            const BYTE* next = rec;
            if (!AdvanceRecord(&next, start, end)) break;
            rec = next;
        }
    }

    g->particleCount++;
    g->spawnCounter++;
}

// =============================================================================
// Temporary stubs from Task 3 (update / draw are implemented in Tasks 5-7)
// =============================================================================
BOOL UpdateEffectFrame(Effect* e)
{
    (void)e;
    return TRUE;
}

BOOL DrawEffectGroup(EffectGroup* g)
{
    (void)g;
    return TRUE;
}

// draw groups, sub-effects, start sounds
BOOL DrawEffectFrame(Effect* e)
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
