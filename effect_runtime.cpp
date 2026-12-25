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
    child->transformFromParent = true; // AltanaView group+0x5d
}

// Current group update delta used when a particle spawns a child group via
// list2 0x3C (AltanaView passes the spawn dt through to FUN_0040e600).
static float s_spawnDt = 1.0f / 60.0f;

// AltanaView FUN_0040e600: grow-style spawn of spawnBatchCount particles into
// a child group. FUN_0040e650 ends with a FUN_0040f4b0(child, particle, dt)
// call, so every newly spawned child particle receives one frame update.
static void SpawnChildBatch(EffectGroup* child, float dt)
{
    if (!child || !child->particles) return;
    int batch = child->spawnBatchCount > 0 ? child->spawnBatchCount : child->spawnCount;
    if (batch <= 0) batch = 1;
    int stride = ParticleStrideOf(child);
    for (int i = 0; i < batch; i++) {
        if (child->particleCount >= child->particleCap) break;
        int before = child->particleCount;
        SpawnParticle(child);
        if (child->particleCount > before)
            ParticleFrameUpdate(child, child->particles + before * stride, dt);
    }
}

static bool ListRange(const EffectGroup* g, int index, const BYTE** start, const BYTE** end)
{
    if (!g || !g->payloadCopy || index < 0 || index >= 4 || !g->list[index]) return false;
    *start = g->list[index];
    *end = g->payloadCopy + g->payloadSize;
    return *start + 4 <= *end;
}

static bool List2Range(const EffectGroup* g, const BYTE** start, const BYTE** end)
{
    return ListRange(g, 1, start, end);
}

static void BuildParticleMatrix(EffectGroup* g, BYTE* p, bool viewBasis,
                                bool groundCorrection);
static void GetCameraBasisAndEye(D3DXMATRIX* basis, float eye[3]);

// AltanaView FUN_0040e650 0x08/0x41: D3DXVec3Normalize on the particle's
// relative position field (pos starts at zero; the group anchor is added only
// when the draw/child matrix is built).
static bool DirectionFromPosition(BYTE* p, float out[3])
{
    const float* pos = PF(p, P_DW_POS);
    float dx = pos[0];
    float dy = pos[1];
    float dz = pos[2];
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len <= 0.0f) return false;
    out[0] = dx / len;
    out[1] = dy / len;
    out[2] = dz / len;
    return true;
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
                             const BYTE* rec, int len)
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
        // AltanaView FUN_0040e650: radius = rec+8 + rand*rec+4,
        // yaw = rand*2pi, pitch = rand*(pi/2) - pi/2.
        // pos += (cos(pitch)cos(yaw), sin(pitch), cos(pitch)sin(yaw)) * radius
        if (!RecHasField(rec, len, 4, 8)) break;
        float radius = *(const float*)(rec + 8) + Rand01() * *(const float*)(rec + 4);
        float yaw   = Rand01() * 6.2831853f;
        float pitch = Rand01() * 1.57079637f - 1.57079637f;
        float cp = cosf(pitch);
        pos[0] += cp * cosf(yaw) * radius;
        pos[1] += sinf(pitch) * radius;
        pos[2] += cp * sinf(yaw) * radius;
        break;
    }

    case 0x07: {
        // AltanaView FUN_0040e650: speed = rec+8 + rand*rec+4, yaw = rand*2pi,
        // pitch = rand*(pi/2)-pi/2, rotation = Rz(rec+0x18) * Ry(rec+0x1c),
        // pos += TransformNormal(vec, rotation); channel is not modified.
        if (!RecHasField(rec, len, 0x1C, 4)) break;
        float rad   = *(const float*)(rec + 8) + Rand01() * *(const float*)(rec + 4);
        float yaw   = Rand01() * 6.2831853f;
        float pitch = Rand01() * 1.57079637f - 1.57079637f;
        float cp = cosf(pitch);
        D3DXVECTOR3 v(
            cp * cosf(yaw) * *(const float*)(rec + 0x0C) * rad,
            sinf(pitch) * *(const float*)(rec + 0x10) * rad,
            cp * sinf(yaw) * *(const float*)(rec + 0x14) * rad);
        D3DXMATRIX rz, ry, rm;
        D3DXMatrixRotationZ(&rz, *(const float*)(rec + 0x18));
        D3DXMatrixRotationY(&ry, *(const float*)(rec + 0x1C));
        D3DXMatrixMultiply(&rm, &rz, &ry);
        D3DXVECTOR3 out;
        D3DXVec3TransformNormal(&out, &v, &rm);
        pos[0] += out.x;
        pos[1] += out.y;
        pos[2] += out.z;
        break;
    }

    case 0x08:
    case 0x41: {
        // AltanaView FUN_0040e650: normalize the particle's relative pos and
        // add direction * (rec+4) (0x41: multiplied by Rand01) to the channel.
        if (!RecHasField(rec, len, 4, 4)) break;
        float amount = *(const float*)(rec + 4);
        if (type == 0x41) amount *= Rand01();
        float dir[3];
        if (!DirectionFromPosition(p, dir)) break;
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
        // AltanaView FUN_0040e650 exact spiral placement:
        // rad = rec+8 + rand*rec+4
        // angle = rec+0x2c == 0 ? rand*2pi : spawnCounter*2pi/(rec+0x2c+1)
        // range = rec+0x20 + uniform(-rec+0x24, +rec+0x24)
        // vec = (cos(range)*rec+0xc*cos(angle)*rad,
        //        sin(range)*rec+0x10*rad,
        //        cos(range)*rec+0x14*sin(angle)*rad)
        // rotation = Rz(rec+0x18) * Ry(rec+0x1c)
        // pos += TransformNormal(vec, rotation)
        float fRange = FieldF(rec, len, 4, 0.0f);
        float fBase  = FieldF(rec, len, 8, 0.0f);
        float sx     = FieldF(rec, len, 0x0C, 0.0f);
        float sy     = FieldF(rec, len, 0x10, 0.0f);
        float sz     = FieldF(rec, len, 0x14, 0.0f);
        float rotZ   = FieldF(rec, len, 0x18, 0.0f);
        float rotY   = FieldF(rec, len, 0x1C, 0.0f);
        float baseY  = FieldF(rec, len, 0x20, 0.0f);
        float rangeY = FieldF(rec, len, 0x24, 0.0f);
        int div = RecHasField(rec, len, 0x2C, 4) ? *(const int*)(rec + 0x2C) : 0;

        float rad = Rand01() * fRange + fBase;
        float ang = (div == 0)
            ? (Rand01() * 6.2831853f)
            : ((float)g->spawnCounter * 6.2831853f) / (float)(div + 1);
        float rng = baseY + (Rand01() * 2.0f - 1.0f) * rangeY;
        float cr = cosf(rng), sr = sinf(rng);
        float ca = cosf(ang), sa = sinf(ang);
        D3DXVECTOR3 v(cr * sx * ca * rad,
                      sr * sy * rad,
                      cr * sz * sa * rad);
        D3DXMATRIX rz, ry, rm;
        D3DXMatrixRotationZ(&rz, rotZ);
        D3DXMatrixRotationY(&ry, rotY);
        D3DXMatrixMultiply(&rm, &rz, &ry);
        int flag = RecHasField(rec, len, 0x28, 4) ? *(const int*)(rec + 0x28) : 0;
        if (flag == 1 && (g->groupFlags & 0xc) != 0xc) {
            D3DXMATRIX basis;
            GetCameraBasisAndEye(&basis, NULL);
            D3DXMatrixMultiply(&rm, &rm, &basis);
        }
        D3DXVECTOR3 out;
        D3DXVec3TransformNormal(&out, &v, &rm);
        pos[0] += out.x;
        pos[1] += out.y;
        pos[2] += out.z;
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
        if (RecHasField(rec, len, 8, 4)) {
            EffectGroup* child = *(EffectGroup**)(rec + 8);
            if (child) {
                CopyParticleStateToGroup(child, p);
                child->transformFromParent = true; // 0x3C children set +0x5d at load
                SpawnChildBatch(child, s_spawnDt);
            }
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
        // AltanaView FUN_0040e650 passes the parent particle lifetime as the
        // child group's duration (FUN_0040d5a0 param_3).
        EffectGroup* child = childChunkPtr
            ? CreateChildGroupFromChunk(g, childChunkPtr, g->lifetimeSec, false)
            : NULL;
        ext[0].p = child;
        if (child) {
            if (type == 0x44) {
                CopyParticleStateToGroup(child, p);   // full state block copy
            } else {
                // AltanaView: child+0x5d=1, then FUN_0040f8b0(parent particle,
                // child+0x60). Build from the parent particle's current
                // pos/rot/scale instead of copying the group transform.
                // AltanaView 0x6A passes f8b0 arg3=1 (camera basis);
                // 0x53 passes arg3=0. Both pass arg4=0 (no ground correction).
                BuildParticleMatrix(g, p, type == 0x6A, false);
                SyncChildTransform(child, (const float*)PF(p, P_DW_MATRIX));
            }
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
        // AltanaView FUN_0040e650 0x67: pos = -channel * lifetimeSec * 60
        // (the source is the channel extension vector, not pos itself).
        if (!ChanOk(stride, ch, 3)) break;
        float lifeFrames = g->lifetimeSec * 60.0f;
        ChanWord* cext = ParticleExt(p, ch);
        pos[0] = -cext[0].f * lifeFrames;
        pos[1] = -cext[1].f * lifeFrames;
        pos[2] = -cext[2].f * lifeFrames;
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
    // AltanaView starts particle pos at zero; the group anchor is added when
    // the particle transform matrix is built (FUN_0040f8b0).

    const BYTE* start = NULL;
    const BYTE* end = NULL;
    if (List2Range(g, &start, &end)) {
        const BYTE* rec = start;
        while (rec + 4 <= end && RecType(rec) != 0) {
            int len = RecLen(rec);
            if (len <= 0 || rec + len > end) break;
            ApplySpawnRecord(g, p, stride, rec, len);
            const BYTE* next = rec;
            if (!AdvanceRecord(&next, start, end)) break;
            rec = next;
        }
    }

    g->particleCount++;
    g->spawnCounter++;
}

// =============================================================================
// Per-frame particle channel updates (design §5.6, AltanaView FUN_0040f4b0)
// =============================================================================

// AltanaView's camera-basis matrix (0x45d694) / camera position (0x45d6e0)
// are the view rotation and eye of the active camera. Palladium's equivalent
// is the current D3D view matrix rotation and its inverse-translation eye.
static void GetCameraBasisAndEye(D3DXMATRIX* basis, float eye[3])
{
    D3DXMATRIX view;
    bool have = false;
    if (g_pD3DDevice) {
        D3DMATRIX m;
        if (SUCCEEDED(g_pD3DDevice->GetTransform(D3DTS_VIEW, &m))) {
            memcpy(&view, &m, sizeof(view));
            have = true;
        }
    }
    if (!have) {
        D3DXVECTOR3 e(0.0f, 0.05f, -5.0f), a(0.0f, 0.0f, 0.0f), u(0.0f, -1.0f, 0.0f);
        D3DXMatrixLookAtLH(&view, &e, &a, &u);
    }
    D3DXMatrixIdentity(basis);
    basis->_11 = view._11; basis->_12 = view._12; basis->_13 = view._13;
    basis->_21 = view._21; basis->_22 = view._22; basis->_23 = view._23;
    basis->_31 = view._31; basis->_32 = view._32; basis->_33 = view._33;
    if (eye) {
        D3DXMATRIX inv;
        if (D3DXMatrixInverse(&inv, NULL, &view)) {
            eye[0] = inv._41; eye[1] = inv._42; eye[2] = inv._43;
        } else {
            eye[0] = 0.0f; eye[1] = 0.05f; eye[2] = -5.0f;
        }
    }
}

// AltanaView FUN_0040f8b0 particle/child transform:
//   default rotation = Rz * Ry * Rx (row-vector); groupFlags & 0x200 selects
//   the alternate Euler formula.
//   scale order: R*S if groupFlags & 2, otherwise S*R.
//   viewBasis = f8b0 arg3 (billboard to camera basis, 0x45d694).
//   groundCorrection = f8b0 arg4 (camera-depth ground scaling using 0x1d0).
//   translation = group anchor + particle pos (pos is relative to anchor).
// The group transform (child follow) is composed on the left; the old
// 0x800000 skip was a Palladium assumption and has been removed.
static void BuildParticleMatrix(EffectGroup* g, BYTE* p, bool viewBasis,
                                bool groundCorrection)
{
    if (!g || !p) return;
    const float* pos = PF(p, P_DW_POS);
    const float* rot = PF(p, P_DW_ROT);
    const float* scl = PF(p, P_DW_SCALE);

    D3DXMATRIX R, S, local, tmp, world;
    D3DXMatrixIdentity(&R);
    if (g->groupFlags & 0x200u) {
        float cx = cosf(rot[0]), sx = sinf(rot[0]);
        float cy = cosf(rot[1]), sy = sinf(rot[1]);
        float cz = cosf(rot[2]), sz = sinf(rot[2]);
        R._11 = cz * cy;
        R._12 = sz * cy;
        R._13 = -sy;
        R._21 = sy * sx * cz - sz * cx;
        R._22 = cz * cx + sz * sy * sx;
        R._23 = sx * cy;
        R._31 = sz * sx + sy * cz * cx;
        R._32 = sz * sy * cx - sx * cz;
        R._33 = cy * cx;
    } else {
        D3DXMatrixRotationZ(&R, rot[2]);
        D3DXMatrixRotationY(&tmp, rot[1]);
        D3DXMatrixMultiply(&R, &R, &tmp);
        D3DXMatrixRotationX(&tmp, rot[0]);
        D3DXMatrixMultiply(&R, &R, &tmp);
    }
    D3DXMatrixScaling(&S, scl[0], scl[1], scl[2]);
    if (g->groupFlags & 0x2u)
        D3DXMatrixMultiply(&local, &R, &S);
    else
        D3DXMatrixMultiply(&local, &S, &R);

    // AltanaView: when flags&0xc0==0 and arg3 != 0, multiply by camera basis.
    // (The flags&0xc0 axis/billboard sub-branches are not implemented yet.)
    if (viewBasis && (g->groupFlags & 0xc0u) == 0) {
        GetCameraBasisAndEye(&tmp, NULL /*unused*/);
        D3DXMatrixMultiply(&local, &local, &tmp);
    }

    local._41 = g->anchor[0] + pos[0];
    local._42 = g->anchor[1] + pos[1];
    local._43 = g->anchor[2] + pos[2];

    if (groundCorrection && (g->groupFlags & 0x200000u) == 0) {
        D3DXMATRIX basis;
        float eye[3];
        GetCameraBasisAndEye(&basis, eye);
        float vx = eye[0] - local._41;
        float vy = eye[1] - local._42;
        float vz = eye[2] - local._43;
        float len = sqrtf(vx * vx + vy * vy + vz * vz);
        if (len > 0.0f) {
            float nx = vx / len, ny = vy / len, nz = vz / len;
            float factor = (len + g->groundValue) / len;
            local._11 *= factor; local._12 *= factor; local._13 *= factor;
            local._21 *= factor; local._22 *= factor; local._23 *= factor;
            local._31 *= factor; local._32 *= factor; local._33 *= factor;
            local._41 = local._41 * factor - g->groundValue * nx;
            local._42 = local._42 * factor - g->groundValue * ny;
            local._43 = local._43 * factor - g->groundValue * nz;
        }
    }

    memcpy(&world, g->transform, 16 * sizeof(float));
    D3DXMatrixMultiply(&world, &world, &local);
    memcpy(PF(p, P_DW_MATRIX), &world, 16 * sizeof(float));
}

static void LogUpdateUnhandled(const EffectGroup* g, int type)
{
    static bool logged[256];
    if (type < 0 || type >= 256 || logged[type]) return;
    logged[type] = true;
    const char* name = (g && g->chunk) ? (const char*)g->chunk : "????";
    LogAppend("%4.4s:[3] type%02X unhandled in update\r\n", name, type);
}

// Child pointers stored in particle channels are only followed when they are
// one of this group's owned children (guards against stale/foreign pointers).
static EffectGroup* FindChildGroup(EffectGroup* g, const void* ptr)
{
    if (!g || !ptr) return NULL;
    int n = g->childCount;
    if (n > MAX_EFFECT_CHILDREN) n = MAX_EFFECT_CHILDREN;
    for (int i = 0; i < n; i++) {
        if (g->children[i] == ptr) return g->children[i];
    }
    return NULL;
}

// fdt is the frame delta (effective dt * 60), matching AltanaView
// FUN_0040f4b0's fVar5 = param_3 * 60.0f used by the integration records.
static void ApplyUpdateRecord(EffectGroup* g, BYTE* p, int stride,
                              const BYTE* rec, int len,
                              float oldRatio, float newRatio, float fdt)
{
    int type = RecType(rec);
    int ch = RecChannel(rec);

    // 0x02 pos.x / 0x05 rot.x / 0x08 scale.x (field = type + 0x1e)
    if (type == 0x02 || type == 0x05 || type == 0x08) {
        if (!ChanOk(stride, ch, 3)) return;
        ChanWord* ext = ParticleExt(p, ch);
        float* dst = PF(p, type + 0x1e);
        dst[0] += ext[0].f * fdt;
        dst[1] += ext[1].f * fdt;
        dst[2] += ext[2].f * fdt;
        return;
    }

    // 0x03/0x06/0x09 integrate rec+4/+8/+12 into the channel vector
    if (type == 0x03 || type == 0x06 || type == 0x09) {
        if (!ChanOk(stride, ch, 3)) return;
        ChanWord* ext = ParticleExt(p, ch);
        for (int i = 0; i < 3; i++)
            ext[i].f += FieldF(rec, len, 4 + i * 4, 0.0f) * fdt;
        return;
    }

    // 0x0F-0x21 keyframe interpolation into field type+0x11; rotation
    // channels 0x12-0x14 carry a pi factor, everything else 1.0.
    if (type >= 0x0F && type <= 0x21) {
        if (!ChanOk(stride, ch + 1, 1)) return;
        float factor = (type >= 0x12 && type <= 0x14) ? 3.14159265f : 1.0f;
        EvalKeyframe(ParticleExt(p, ch + 1), PF(p, type + 0x11),
                     oldRatio, newRatio, factor);
        return;
    }

    // 0x25 copy the particle fixed state block into the channel's child group
    if (type == 0x25) {
        if (!ChanOk(stride, ch, 1)) return;
        EffectGroup* child = FindChildGroup(g, ParticleExt(p, ch)->p);
        if (child) CopyParticleStateToGroup(child, p);
        return;
    }

    // 0x27 / 0x28 UV offset U/V += rec+4 * fdt (field = type + 6)
    if (type == 0x27 || type == 0x28) {
        PF(p, type + 6)[0] += FieldF(rec, len, 4, 0.0f) * fdt;
        return;
    }

    // 0x2C exponential scale of the channel vector by rec+4^(dt*60)
    if (type == 0x2C) {
        if (!ChanOk(stride, ch, 3)) return;
        float factor = powf(FieldF(rec, len, 4, 1.0f), fdt);
        ChanWord* ext = ParticleExt(p, ch);
        ext[0].f *= factor;
        ext[1].f *= factor;
        ext[2].f *= factor;
        return;
    }

    // 0x35-0x37 keyframe interpolation into P_DW_TEXPARAM[0..2] (field = type+2)
    if (type >= 0x35 && type <= 0x37) {
        if (!ChanOk(stride, ch + 1, 1)) return;
        EvalKeyframe(ParticleExt(p, ch + 1), PF(p, type + 2),
                     oldRatio, newRatio, 1.0f);
        return;
    }

    // 0x33 / 0x46 synchronize the channel's child group transform from the
    // parent particle's matrix (AltanaView FUN_0040f8b0 equivalent).
    if (type == 0x33 || type == 0x46) {
        if (!ChanOk(stride, ch, 1)) return;
        EffectGroup* child = FindChildGroup(g, ParticleExt(p, ch)->p);
        if (child) {
            // AltanaView f4b0: 0x46 passes arg3=1, 0x33 passes arg3=0;
            // arg4=0 for both.
            BuildParticleMatrix(g, p, type == 0x46, false);
            SyncChildTransform(child, (const float*)PF(p, P_DW_MATRIX));
        }
        return;
    }

    LogUpdateUnhandled(g, type);
}

void ParticleFrameUpdate(EffectGroup* g, BYTE* p, float dt)
{
    if (!g || !p) return;
    int stride = ParticleStrideOf(g);

    // Lifetime ratio and effective dt follow AltanaView FUN_0040f4b0:
    // - newAge < lifetime: ratio = newAge / lifetime, full dt integrated.
    // - newAge crosses lifetime: ratio = 1.0, integration dt is clamped to
    //   the remaining lifetime (lifetime - oldAge).
    // - already at/over lifetime at entry: ratio = 1.0, effective dt = 0
    //   (no further list3 integration).
    // - lifetimeSec <= 0: ratio = 0.0 (zero-lifetime branch); age still
    //   advances and the full dt is integrated, matching AltanaView.
    float lifetime = g->lifetimeSec;
    float oldAge = PF(p, P_DW_AGE)[0];
    float oldRatio = PF(p, P_DW_RATIO)[0];
    float age = oldAge + dt;
    float newRatio;
    float effDt = dt;
    if (lifetime <= 0.0f || age < lifetime) {
        newRatio = (lifetime > 0.0f) ? age / lifetime : 0.0f;
        if (newRatio < 0.0f) newRatio = 0.0f;
        if (newRatio > 1.0f) newRatio = 1.0f;
    } else {
        newRatio = 1.0f;
        effDt = (lifetime > oldAge) ? (lifetime - oldAge) : 0.0f;
    }
    PF(p, P_DW_AGE)[0] = age;
    PF(p, P_DW_RATIO)[0] = newRatio;

    // AltanaView FUN_0040f4b0 computes fVar5 = param_3 * 60.0f and uses it
    // for the list3 integration records (0x02/03/05/06/08/09/27/28/2C).
    float fdt = effDt * 60.0f;

    const BYTE* start = NULL;
    const BYTE* end = NULL;
    if (ListRange(g, 2, &start, &end)) {
        const BYTE* rec = start;
        while (rec + 4 <= end && RecType(rec) != 0) {
            int len = RecLen(rec);
            if (len <= 0 || rec + len > end) break;
            ApplyUpdateRecord(g, p, stride, rec, len, oldRatio, newRatio, fdt);
            const BYTE* next = rec;
            if (!AdvanceRecord(&next, start, end)) break;
            rec = next;
        }
    }

    // AltanaView FUN_0040e300: arg3 = groupFlags & 1 (billboard), arg4 = 1
    // (ground correction) when building the draw matrix.
    BuildParticleMatrix(g, p, (g->groupFlags & 1u) != 0, true);
}

// =============================================================================
// Group update, child lifecycle and timeline (design §5.7 / §5.9)
// =============================================================================

static bool IsZeroTransform(const float t[16])
{
    for (int i = 0; i < 16; i++)
        if (t[i] != 0.0f) return false;
    return true;
}

// AltanaView FUN_0040e580 (list1 type 0x11, rec+4 != 0):
// - skipped when the transform was initialized from a parent (group+0x5d).
// - otherwise zeroes the 4x4 matrix and sets the diagonal to 1.0.
// AltanaView also builds a rotation matrix from a per-file table when
// (chunk[0x10] & 8) is set and applies a constant scale when
// groupFlags & 0x20000; neither table/constant exists in Palladium, so the
// identity matrix is used for those cases as well. Groups without a type 0x11
// record still start from identity instead of an all-zero matrix.
static void InitGroupTransform(EffectGroup* g)
{
    if (!g || g->transformFromParent) return;

    bool hasType11 = false;
    const BYTE* start = NULL;
    const BYTE* end = NULL;
    if (ListRange(g, 0, &start, &end)) {
        const BYTE* rec = start;
        while (rec + 4 <= end && RecType(rec) != 0) {
            int len = RecLen(rec);
            if (len <= 0 || rec + len > end) break;
            if (RecType(rec) == 0x11 && RecHasField(rec, len, 4, 4) &&
                *(const DWORD*)(rec + 4) != 0)
                hasType11 = true;
            const BYTE* next = rec;
            if (!AdvanceRecord(&next, start, end)) break;
            rec = next;
        }
    }

    if (hasType11 || IsZeroTransform(g->transform)) {
        ZeroMemory(g->transform, sizeof(g->transform));
        g->transform[0] = g->transform[5] = 1.0f;
        g->transform[10] = g->transform[15] = 1.0f;
    }
}

// Before freeing a completed child group, drop every reference to it from
// the parent: particle extension channel words and the list2 0x3C / list4
// 0x01 records that hold the child pointer at rec+8.
static void ClearChildReferences(EffectGroup* g, const EffectGroup* child)
{
    if (!g || !child) return;

    if (g->particles) {
        int stride = ParticleStrideOf(g);
        int extWords = (stride - PARTICLE_BASE_BYTES) / 4;
        for (int i = 0; i < g->particleCount; i++) {
            ChanWord* ext = (ChanWord*)(g->particles + i * stride + PARTICLE_BASE_BYTES);
            for (int w = 0; w < extWords; w++) {
                if (ext[w].p == child) ext[w].p = NULL;
            }
        }
    }

    for (int li = 1; li <= 3; li += 2) { // list2, list4
        const BYTE* start = NULL;
        const BYTE* end = NULL;
        if (!ListRange(g, li, &start, &end)) continue;
        const BYTE* rec = start;
        while (rec + 4 <= end && RecType(rec) != 0) {
            int len = RecLen(rec);
            if (len <= 0 || rec + len > end) break;
            int type = RecType(rec);
            if (((li == 1 && type == 0x3C) || (li == 3 && type == 0x01)) &&
                RecHasField(rec, len, 8, 4)) {
                BYTE* mutableRec = (BYTE*)rec;
                if (*(EffectGroup**)(mutableRec + 8) == child)
                    *(EffectGroup**)(mutableRec + 8) = NULL;
            }
            const BYTE* next = rec;
            if (!AdvanceRecord(&next, start, end)) break;
            rec = next;
        }
    }
}

static void RemoveChildAt(EffectGroup* g, int index)
{
    if (!g || index < 0 || index >= g->childCount) return;
    for (int k = index; k + 1 < g->childCount; k++)
        g->children[k] = g->children[k + 1];
    g->childCount--;
    g->children[g->childCount] = NULL;
}

// AltanaView FUN_00410090: called for a particle whose age crossed lifetime.
// list4 0x01 children copy the particle state and spawn their batch with the
// negative overrun dt; list4 0x05 (group+0x5e) restarts the particle.
static void HandleParticleExpiry(EffectGroup* g, BYTE* p, float overrunDt)
{
    const BYTE* start = NULL;
    const BYTE* end = NULL;
    if (ListRange(g, 3, &start, &end)) {
        const BYTE* rec = start;
        while (rec + 4 <= end && RecType(rec) != 0) {
            int len = RecLen(rec);
            if (len <= 0 || rec + len > end) break;
            if (RecType(rec) == 0x01 && RecHasField(rec, len, 8, 4)) {
                EffectGroup* child = *(EffectGroup**)(rec + 8);
                if (child) {
                    CopyParticleStateToGroup(child, p);
                    SpawnChildBatch(child, overrunDt);
                }
            }
            const BYTE* next = rec;
            if (!AdvanceRecord(&next, start, end)) break;
            rec = next;
        }
    }
    if (!g->persistParticles) return;

    ChanWord* w = (ChanWord*)p;
    w[P_DW_RATIO].f = 0.0f;
    w[P_DW_AGE].f = 0.0f;
    float* rot = PF(p, P_DW_ROT);
    for (int i = 0; i < 3; i++) {
        float q = floorf(rot[i] / 6.2831853f);
        rot[i] -= q * 6.2831853f;
    }
    float* uv = PF(p, P_DW_UV);
    uv[0] -= floorf(uv[0]);
    uv[1] -= floorf(uv[1]);
    int stride = ParticleStrideOf(g);
    if (ListRange(g, 1, &start, &end)) {
        const BYTE* rec = start;
        while (rec + 4 <= end && RecType(rec) != 0) {
            int len = RecLen(rec);
            if (len <= 0 || rec + len > end) break;
            int type = RecType(rec);
            if (((type >= 0x21 && type <= 0x2F) ||
                 (type >= 0x33 && type <= 0x36) ||
                 (type >= 0x59 && type <= 0x5B)) &&
                RecHasField(rec, len, 8, 4)) {
                int ch = RecChannel(rec);
                if (ChanOk(stride, ch + 1, 1))
                    ParticleExt(p, ch + 1)->p = *(const void**)(rec + 8);
            }
            const BYTE* next = rec;
            if (!AdvanceRecord(&next, start, end)) break;
            rec = next;
        }
    }
    ParticleFrameUpdate(g, p, overrunDt);
}

// Time-based spawn, per-particle update/expiry and recursive child lifecycle
// (AltanaView FUN_0040e0b0 equivalent, design §5.7).
void GroupUpdate(EffectGroup* g, float dt)
{
    if (!g) return;
    if (dt < 0.0f) dt = 0.0f;
    s_spawnDt = dt;

    InitGroupTransform(g);

    // AltanaView FUN_0040e0b0 updates existing particles and removes expired
    // ones before running the spawn loop.
    if (g->particles) {
        int stride = ParticleStrideOf(g);
        int i = 0;
        while (i < g->particleCount) {
            BYTE* p = g->particles + i * stride;
            ParticleFrameUpdate(g, p, dt);
            float age = ((ChanWord*)p)[P_DW_AGE].f;
            // AltanaView keeps dead particles when list4 0x05 set group+0x5e
            // and always keeps lifetime<=0 particles (f4b0 returns alive=1).
            if (g->lifetimeSec > 0.0f && age >= g->lifetimeSec) {
                float overrun = age - g->lifetimeSec;
                HandleParticleExpiry(g, p, overrun);
                if (!g->persistParticles) {
                    int remaining = g->particleCount - i - 1;
                    if (remaining > 0)
                        memmove(p, p + stride, (size_t)remaining * stride);
                    g->particleCount--;
                    ZeroMemory(g->particles + g->particleCount * stride, stride);
                } else {
                    i++;
                }
            } else {
                i++;
            }
        }
    }

    g->frameAccum += dt;
    if (g->spawnBatchCount <= 0 && g->spawnCount > 0)
        g->spawnBatchCount = g->spawnCount;

    if (g->spawnTimerSec > 0.0f)
        g->spawnTimerSec -= dt;
    int batch = g->spawnBatchCount > 0 ? g->spawnBatchCount : 1;
    int stride = ParticleStrideOf(g);
    while (g->spawnTimerSec <= 0.0f && g->frameAccum < g->durationSec) {
        // AltanaView spawns with dt = +0x58 - +0x50 (time since the exact
        // spawn time) and FUN_0040e650 ends with FUN_0040f4b0(particle, dt).
        float spawnDt = (g->spawnTimerSec < 0.0f) ? -g->spawnTimerSec : dt;
        s_spawnDt = spawnDt;
        for (int i = 0; i < batch; i++) {
            int before = g->particleCount;
            SpawnParticle(g);
            if (g->particleCount > before) {
                BYTE* np = g->particles + before * stride;
                ParticleFrameUpdate(g, np, spawnDt);
            }
        }
        g->spawnTimerSec += g->spawnPeriodSec;
        if (g->spawnPeriodSec <= 0.0f) break; // malformed: avoid spinning
    }
    s_spawnDt = dt;
    if (g->frameAccum >= g->durationSec)
        g->dying = true;

    // Recursive child update; free children that finished (dying and empty).
    for (int ci = 0; ci < g->childCount && ci < MAX_EFFECT_CHILDREN; ) {
        EffectGroup* child = g->children[ci];
        if (!child) {
            RemoveChildAt(g, ci);
            continue;
        }
        GroupUpdate(child, dt);
        if (!child->noAutoEnd && child->dying && child->particleCount == 0) {
            ClearChildReferences(g, child);
            FreeGroupData(child);
            delete child;
            RemoveChildAt(g, ci);
            continue;
        }
        ci++;
    }
}

// Create a sub-schedule from a type-7 chunk id (AltanaView FUN_00410350).
// Returns NULL when the id cannot be resolved in the loaded contexts (the
// current DAT, then the shared DAT). Used by timeline 0x3B and 0x57, which
// need to know whether a sub-schedule was actually created.
static Effect* SpawnSubSchedule(Effect* e, DWORD id)
{
    if (!e || e->subCount >= MAX_EFFECT_CHILDREN) return NULL;
    FFXIFile* used = NULL;
    DATHEAD* chunk = FindChunkFallback(e->file, id, 7, &used);
    if (!chunk) return NULL;
    Effect* sub = new Effect();
    ZeroMemory(sub, sizeof(Effect));
    sub->file = used ? used : e->file;
    SetupMainChunk(sub, (BYTE*)chunk);
    e->subEffects[e->subCount++] = sub;
    return sub;
}

// Timeline processing + group/sub-effect/sound updates (design §5.9,
// AltanaView FUN_004103d0 equivalent).
BOOL UpdateEffectFrame(Effect* e)
{
    if (!e || !e->mainChunk) return FALSE;

    BYTE* rec = e->timeline;
    if (rec && *rec != '\0') {
        if (e->eventTime <= e->frame) {
            do {
                if (*rec == 0) break;
                int op = *rec;
                short delta = *(short*)(rec + 4);
                short arg   = *(short*)(rec + 6);
                int eventTimeAtRec = e->eventTime;
                BYTE* next = NULL;
                bool stopTimeline = false;

                switch (op) {
                case 0x02: {
                    int before = e->groupCount;
                    CreateEffectGroup(e, (int)arg, *(int*)(rec + 8));
                    if (e->groupCount > before) {
                        EffectGroup* g = e->groups[e->groupCount - 1];
                        int catchup = e->frame - eventTimeAtRec;
                        if (g && catchup > 0)
                            GroupUpdate(g, (float)catchup / 60.0f);
                    }
                    next = TimelineNext(rec);
                    break;
                }
                case 0x03: {
                    int before = e->subCount;
                    SpawnSubEffect(e, (int)arg, *(int*)(rec + 8));
                    if (e->subCount > before) {
                        Effect* sub = e->subEffects[e->subCount - 1];
                        if (sub) UpdateEffectFrame(sub);
                    }
                    next = TimelineNext(rec);
                    break;
                }
                case 0x0A:
                case 0x0B:
                case 0x4A:
                case 0x53:
                case 0x60:
                    SpawnSoundElement(e, (int)arg, *(int*)(rec + 8));
                    next = TimelineNext(rec);
                    break;
                case 0x3C:
                    // target-schedule flag is never set standalone: no-op
                    next = TimelineNext(rec);
                    break;
                case 0x3D:
                    // '=': skip through the next 0x3E block end marker
                    next = TimelineSkipToAfter(rec, 0x3E);
                    break;
                case 0x69:
                    // 'i': jump to the timeline terminator and stop
                    next = TimelineSkipToEnd(rec);
                    stopTimeline = true;
                    break;
                case 0x3F: {
                    // '?' (AltanaView branch 0x410575): same as 0x02 but the
                    // group id is at rec+0x10 (two-ID payload: rec+8 holds the
                    // old group id, which AltanaView ignores).
                    if (RecLen(rec) >= 0x14) {
                        int before = e->groupCount;
                        CreateEffectGroup(e, (int)arg, *(int*)(rec + 0x10));
                        if (e->groupCount > before) {
                            EffectGroup* g = e->groups[e->groupCount - 1];
                            int catchup = e->frame - eventTimeAtRec;
                            if (g && catchup > 0)
                                GroupUpdate(g, (float)catchup / 60.0f);
                        }
                    } else {
                        static bool logged3f = false;
                        if (!logged3f) {
                            logged3f = true;
                            LogAppend("%4.4s: timeline op 3F record too short\r\n", (char*)e->mainChunk);
                        }
                    }
                    next = TimelineNext(rec);
                    break;
                }
                case 0x3B: {
                    // ';' (AltanaView branch 0x410719): create a sub-schedule
                    // (FUN_00410350, source = common file context), catch-up
                    // update it, then set done (+0x20) / remaining = 0 and
                    // stop the current timeline. Only terminate on success.
                    DWORD id = RecLen(rec) >= 0x0c ? *(DWORD*)(rec + 8) : 0;
                    Effect* sub = SpawnSubSchedule(e, id);
                    if (sub) {
                        UpdateEffectFrame(sub);
                        next = TimelineSkipToEnd(rec);
                        stopTimeline = true;
                    } else {
                        static bool logged3b = false;
                        if (!logged3b) {
                            logged3b = true;
                            LogAppend("%4.4s: timeline op 3B sub-schedule %4.4s not found\r\n",
                                      (char*)e->mainChunk, (char*)&id);
                        }
                        next = TimelineNext(rec);
                    }
                    break;
                }
                case 0x57: {
                    // 'W' (AltanaView branch 0x4108b1): FUN_0040a830 resolves
                    // a type-7 chunk across the world list of loaded file
                    // contexts, then FUN_00410350 spawns a sub-schedule from
                    // it. Standalone Palladium's loaded contexts are the
                    // current DAT and the shared DAT.
                    DWORD id = RecLen(rec) >= 0x0c ? *(DWORD*)(rec + 8) : 0;
                    Effect* sub = SpawnSubSchedule(e, id);
                    if (sub) {
                        UpdateEffectFrame(sub);
                    } else {
                        static bool logged57 = false;
                        if (!logged57) {
                            logged57 = true;
                            LogAppend("%4.4s: timeline op 57 reference %4.4s unresolved\r\n",
                                      (char*)e->mainChunk, (char*)&id);
                        }
                    }
                    next = TimelineNext(rec);
                    break;
                }
                case 0x05: {
                    // FUN_0040ab60 -> FUN_0040afe0/FUN_00409060: looks up
                    // 3-char named type-0x2b chunks (e.g. 'ws0?', 'ma0?')
                    // and starts animation objects in world/environment
                    // manager slots (world+0x2c, world+0xd5/+0xd9). Palladium
                    // has no world/environment renderer; only time advances.
                    static bool logged05 = false;
                    if (!logged05) {
                        logged05 = true;
                        DWORD id = RecLen(rec) >= 0x0c ? *(DWORD*)(rec + 8) : 0;
                        LogAppend("%4.4s: timeline op 05 world action %4.4s unsupported, skipped\r\n",
                                  (char*)e->mainChunk, (char*)&id);
                    }
                    next = TimelineNext(rec);
                    break;
                }
                default:
                    // Unhandled ops: only this record's delta time is applied.
                    next = TimelineNext(rec);
                    break;
                }

                if (!next || next <= rec) break; // malformed: stop safely
                rec = next;
                e->timeline = rec;
                e->eventTime += (int)delta;
                if (stopTimeline) break;
            } while (e->eventTime <= e->frame && *rec != 0);
        }
        e->frame++;
    }

    for (int i = 0; i < e->groupCount; i++)
        GroupUpdate(e->groups[i], 1.0f / 60.0f);

    for (int i = 0; i < e->subCount; i++)
        UpdateEffectFrame(e->subEffects[i]);

    for (int i = 0; i < e->soundCount; i++) {
        SoundElement* s = e->sounds[i];
        if (s && s->chunk && s->curTime < s->maxTime)
            s->curTime++;
    }
    return TRUE;
}

// =============================================================================
// Group rendering (design §5.8, AltanaView FUN_0040e460)
// =============================================================================
// Draw every particle of the group with the element's DrawWithParams.
// overrideTex NULL = element's own textures (pass 1); non-NULL = type 0x55
// override texture bound for every draw call (pass 2). On the override pass
// the particle's P_DW_TEXCOLOR / P_DW_TEXPARAM are forwarded to the element
// (AltanaView FUN_0040bf00).
static void DrawGroupParticles(EffectGroup* g, int stride, IDirect3DTexture9* overrideTex,
                                bool overridePass)
{
    if (!g || !g->element || !g->particles) return;
    for (int i = 0; i < g->particleCount; i++) {
        BYTE* p = g->particles + i * stride;
        ChanWord* w = (ChanWord*)p;

        D3DMATRIX world;
        memcpy(&world, &w[P_DW_MATRIX], 16 * sizeof(float));
        DWORD colorMul = PackColorRGBA(w[P_DW_COLOR].f,     w[P_DW_COLOR + 1].f,
                                       w[P_DW_COLOR + 2].f, w[P_DW_COLOR + 3].f);
        float uvU = w[P_DW_UV].f;
        float uvV = w[P_DW_UV + 1].f;
        float t   = w[P_DW_RATIO].f;

        const float* texColor = NULL;
        const float* texParam = NULL;
        float tc[4], tp[3];
        if (overridePass) {
            for (int k = 0; k < 4; k++) tc[k] = w[P_DW_TEXCOLOR + k].f;
            for (int k = 0; k < 3; k++) tp[k] = w[P_DW_TEXPARAM + k].f;
            texColor = tc;
            texParam = tp;
        }

        g->element->DrawWithParams(&world, t, colorMul, uvU, uvV, overrideTex,
                                   texColor, texParam);
    }
}

// Restore the render states RenderFrame expects before DrawEffectFrame so the
// next group, sub-effect or HUD text starts from the same defaults.
static void ResetEffectRenderStates(void)
{
    g_pD3DDevice->SetRenderState(D3DRS_ZENABLE, FALSE);
    g_pD3DDevice->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    g_pD3DDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    g_pD3DDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    g_pD3DDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    g_pD3DDevice->SetTexture(0, NULL);
    D3DXMATRIX identity;
    D3DXMatrixIdentity(&identity);
    g_pD3DDevice->SetTransform(D3DTS_WORLD, &identity);
}

BOOL DrawEffectGroup(EffectGroup* g)
{
    if (!g) return FALSE;
    if (!g_pD3DDevice) return FALSE;
    // AltanaView evaluates +0x1b8 (element) first and does nothing at all when
    // it is NULL; particles of element-less groups are never drawn.
    if (!g->element) return TRUE;

    int stride = ParticleStrideOf(g);
    if (stride <= 0) return TRUE;

    DWORD gf = g->groupFlags;
    DWORD blend = g->blendFlags;

    // Blend states (REA of FUN_0040e460):
    //   D3DRS_BLENDOP   = (blendFlags & 2) ? REVSUBTRACT : ADD
    //   D3DRS_DESTBLEND = (blendFlags & 4) ? INVSRCALPHA : ONE
    // SRCBLEND is fixed to SRCALPHA. AltanaView assumes ALPHABLENDENABLE is
    // enabled globally; RenderFrame never enables it, so enable per group.
    g_pD3DDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    g_pD3DDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_BLENDOP,
        (blend & 2) ? D3DBLENDOP_REVSUBTRACT : D3DBLENDOP_ADD);
    g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND,
        (blend & 4) ? D3DBLEND_INVSRCALPHA : D3DBLEND_ONE);

    // Z states (REA of FUN_0040e460: state 0x0e = ZWRITEENABLE, 0x07 = ZENABLE):
    //   ZWRITEENABLE = (groupFlags >> 12) & 1
    //   ZENABLE      = ((groupFlags & 0xf) != 0xD)
    // AltanaView does not touch CULLMODE, so keep RenderFrame's D3DCULL_NONE
    // for every group (design §5.8 "or current convention").
    g_pD3DDevice->SetRenderState(D3DRS_ZWRITEENABLE, (gf & 0x1000) ? TRUE : FALSE);
    g_pD3DDevice->SetRenderState(D3DRS_ZENABLE, ((gf & 0xf) != 0xD) ? TRUE : FALSE);

    // Texture stage / sampler states restored from the pre-refactor
    // DrawEffectGroup (texture * vertex diffuse, linear filtering).
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE4X);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE4X);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    g_pD3DDevice->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    g_pD3DDevice->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    g_pD3DDevice->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);

    // Shared default texture substitution: Palladium has no shared white
    // texture, so NULL (untextured) is used (design §5.8).
    if (gf & 0x100000) g_pD3DDevice->SetTexture(0, NULL);

    // Pass 1: element's own textures.
    DrawGroupParticles(g, stride, NULL, false);

    // Pass 2 (type 0x55 texture + type1 flag 0x01000000): draw the same
    // particles again with the override texture and additive destination.
    // AltanaView FUN_0040e460 only sets ZWRITEENABLE=0 here; ZENABLE keeps
    // its pass-1 value.
    if ((gf & 0x01000000) && g->overrideTex) {
        g_pD3DDevice->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        g_pD3DDevice->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        g_pD3DDevice->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        DrawGroupParticles(g, stride, g->overrideTex, true);
    }

    ResetEffectRenderStates();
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
