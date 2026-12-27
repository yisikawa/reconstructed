#include "palladium.h"
#include "effect_altana_default_context.h"
#include "sound.h"
#include "effect_elements.h"
#include "effect_channel.h"

EffectPtr g_pEffect;
char g_schedules[MAX_SCHEDULES][5];
int  g_scheduleCount = 0;
char g_selectedSchedule[5] = "";

// Chunk-resolution context (no external chunk list in standalone Palladium).
static RuntimeContext g_defaultRuntimeContext;
static FileContext    g_defaultFileContext;

// AltanaView default 'tar ' (type 0x29) transform context used by effects.
static AltanaTransformTableOwner g_defaultAltanaTransformOwner = {
    { 0, 0, 0, 0, 0, 0 },
    (const GroupTransformEntry*)g_altanaDefaultTransformTable,
    &g_altanaDefaultExternalValue,
};
static AltanaTransformContext g_defaultAltanaTransformContext = {
    { 0, 0 },
    &g_defaultAltanaTransformOwner,
    (BYTE*)g_altanaDefaultSlots,
    g_altanaDefaultSlotCount,
};
static AltanaTransformRoot g_defaultAltanaTransformRoot = {
    { 0, 0, 0 },
    &g_defaultAltanaTransformContext,
};

void InitAltanaDefaultContext(Effect* e)
{
    if (!e) return;
    if (e->transformRoot) return;
    e->transformRoot = &g_defaultAltanaTransformRoot;
}

// =============================================================================
// Effect parsing / particle system / rendering
// =============================================================================
// free child groups, element object, particle buffer and owned payload copy
void FreeGroupData(EffectGroup* g)
{
    if (!g) return;
    for (size_t i = 0; i < g->children.size(); i++) {
        EffectGroup* c = g->children[i];
        if (c) {
            FreeGroupData(c);
            delete c;
        }
    }
    g->children.clear();
    if (g->element) {
        g->element->ReleaseChild();
        delete g->element;
        g->element = NULL;
    }
    g->particles.Release();
    if (g->payloadCopy) {
        delete[] g->payloadCopy;
        g->payloadCopy = NULL;
    }
    g->payloadSize = 0;
}

void DestroyEffectGroup(EffectGroup*& g)
{
    if (g) {
        FreeGroupData(g);
        delete g;
        g = NULL;
    }
}

void EffectDeleter::operator()(Effect* e) const
{
    if (e) {
        FreeEffect(e);
        delete e;
    }
}

// recursive effect free
BOOL FreeEffect(Effect* e)
{
    for (size_t i = 0; i < e->groups.size(); i++)
        DestroyEffectGroup(e->groups[i]);
    e->groups.clear();

    for (size_t i = 0; i < e->subEffects.size(); i++) {
        Effect* sub = e->subEffects[i];
        if (sub) { FreeEffect(sub); delete sub; }
    }
    e->subEffects.clear();

    for (size_t i = 0; i < e->sounds.size(); i++)
        delete e->sounds[i];
    e->sounds.clear();
    e->mainChunk = NULL;
    return TRUE;
}

// initialize Effect from the 'main' chunk header
BOOL SetupMainChunk(Effect* e, BYTE* chunk)
{
    if (!e || !chunk) return FALSE;
    ChunkView view = GetChunkView(chunk, e->file);
    if (!view.IsValid() || view.size < 0x30) return FALSE;

    DWORD off04 = 0, offTimeline = 0, off0c = 0;
    int mainValue = 0;
    if (!ChunkRead(view, 0x20, &off04) ||
        !ChunkRead(view, 0x24, &offTimeline) ||
        !ChunkRead(view, 0x28, &off0c) ||
        !ChunkRead(view, 0x2c, &mainValue)) return FALSE;
    const unsigned char* p04 = NULL;
    const unsigned char* pTimeline = NULL;
    const unsigned char* p0c = NULL;
    if (!ChunkSlice(view, off04, 1, &p04) ||
        !ChunkSlice(view, offTimeline, 1, &pTimeline) ||
        !ChunkSlice(view, off0c, 1, &p0c)) return FALSE;

    e->mainChunk = chunk;
    e->table04   = (BYTE*)p04;
    e->timeline  = (BYTE*)pTimeline;
    e->table0c   = (BYTE*)p0c;
    e->mainValue = mainValue;
    e->eventTime = 0;
    e->frame     = 0;
    e->groups.clear();
    e->subEffects.clear();
    e->sounds.clear();
    e->remainingTime = 0.0f;
    e->done = false;
    e->targetScheduleEnabled = false;
    if (!e->worldContext) e->worldContext = &g_defaultRuntimeContext;
    if (!e->fileContext) e->fileContext = &g_defaultFileContext;
    g_defaultRuntimeContext.contexts[0] = &g_defaultFileContext;
    g_defaultRuntimeContext.contextCount = 1;
    InitAltanaDefaultContext(e);
    return TRUE;
}

bool ResolveRuntimeChunk(RuntimeContext* w, DWORD id, int type,
                         FileContext** outCtx, BYTE** outChunk)
{
    if (outCtx) *outCtx = NULL;
    if (outChunk) *outChunk = NULL;
    if (!w) return false;
    int nctx = w->contextCount;
    if (nctx > 256) nctx = 256;
    for (int ci = 0; ci < nctx; ci++) {
        FileContext* fc = w->contexts[ci];
        if (!fc || !fc->chunkList || !fc->chunkList->chunks) continue;
        int n = fc->chunkList->count;
        for (int i = 0; i < n; i++) {
            BYTE* c = fc->chunkList->chunks[i];
            if (!c) continue;
            if (*(const DWORD*)c == id && (int)(c[4] & 0x7f) == type) {
                if (outCtx) *outCtx = fc;
                if (outChunk) *outChunk = c;
                return true;
            }
        }
    }
    return false;
}

// find chunk type 7 with the given 4CC id (WinMain passes 'main')
BOOL FindMainChunk(Effect* e, FFXIFile* file, DWORD id)
{
    if (!e || !file || !file->pdat || file->dwSize < 32) return FALSE;
    const BYTE* p = file->pdat;
    DWORD rootFlags = 0;
    memcpy(&rootFlags, p + 4, sizeof(rootFlags));
    if ((rootFlags & 0x7f) != 1) return FALSE;

    size_t off = 0;
    while (off + 16 <= (size_t)file->dwSize) {
        const BYTE* cur = file->pdat + off;
        DWORD chunkFlags = 0;
        DWORD chunkId = 0;
        memcpy(&chunkFlags, cur + 4, sizeof(chunkFlags));
        memcpy(&chunkId, cur, sizeof(chunkId));
        if ((chunkFlags & 0x7f) == 7 && chunkId == id) {
            e->file = file;
            return SetupMainChunk(e, (BYTE*)cur);
        }
        DWORD nxt = (chunkFlags >> 7) & 0x7ffff;
        if (nxt == 0) return FALSE;
        size_t step = (size_t)nxt * 16u;
        if (step > (size_t)file->dwSize - off) return FALSE;
        off += step;
    }
    return FALSE;
}

void SpawnSubEffect(Effect* e, int param, int id)
{
    (void)param;
    if (!e || e->subEffects.size() >= MAX_EFFECT_CHILDREN) return;
    Effect* sub = new Effect();
    e->subEffects.push_back(sub);
    FFXIFile* used = NULL;
    DATHEAD* chunk = FindChunkFallback(e->file, (DWORD)id, 7, &used);
    sub->file = used ? used : e->file;
    if (chunk) SetupMainChunk(sub, (BYTE*)chunk);
}

// Enumerate all type-7 timeline chunks in the loaded DAT as selectable
// schedules (AltanaView-style; names vary: main, mai0, sub0, tgt0, ...).
static bool IsTargetScheduleName(const char* nm)
{
    return strncmp(nm, "tgt", 3) == 0 || strncmp(nm, "trg", 3) == 0 ||
           strncmp(nm, "trs", 3) == 0 || strncmp(nm, "tar", 3) == 0;
}

void EnumerateSchedules(FFXIFile* file)
{
    g_scheduleCount = 0;
    if (!file || !file->pdat || file->dwSize < 16) return;
    size_t off = 0;
    while (off + 16 <= (size_t)file->dwSize) {
        const BYTE* p = file->pdat + off;
        DWORD flags = 0;
        memcpy(&flags, p + 4, sizeof(flags));
        if ((flags & 0x7f) == 7) {
            const char* nm = (const char*)p;
            bool dup = false;
            for (int i = 0; i < g_scheduleCount; i++) {
                if (memcmp(g_schedules[i], nm, 4) == 0) { dup = true; break; }
            }
            if (!dup && g_scheduleCount < MAX_SCHEDULES) {
                memcpy(g_schedules[g_scheduleCount], nm, 4);
                g_schedules[g_scheduleCount][4] = '\0';
                g_scheduleCount++;
            }
        }
        DWORD nxt = (flags >> 7) & 0x7ffff;
        if (nxt == 0) break;
        size_t step = (size_t)nxt * 16u;
        if (step > (size_t)file->dwSize - off) break;
        off += step;
    }
}

void ChooseDefaultSchedule(void)
{
    bool found = false;
    if (g_selectedSchedule[0] != '\0') {
        for (int i = 0; i < g_scheduleCount; i++) {
            if (memcmp(g_schedules[i], g_selectedSchedule, 4) == 0) { found = true; break; }
        }
    }
    if (found) return;
    g_selectedSchedule[0] = '\0';
    if (g_scheduleCount == 0) return;
    // AltanaView.ini uses Schedule=main by default; prefer main, then target
    // schedules, then the first available schedule.
    int pick = -1;
    for (int i = 0; i < g_scheduleCount && pick < 0; i++)
        if (memcmp(g_schedules[i], "main", 4) == 0) pick = i;
    for (int i = 0; i < g_scheduleCount && pick < 0; i++)
        if (IsTargetScheduleName(g_schedules[i])) pick = i;
    if (pick < 0) pick = 0;
    lstrcpynA(g_selectedSchedule, g_schedules[pick], 5);
}

void RefreshScheduleCombo(void)
{
    if (!g_hwndSchedule) return;
    g_panelUpdating = true;
    SendMessageA(g_hwndSchedule, CB_RESETCONTENT, 0, 0);
    int sel = 0;
    for (int i = 0; i < g_scheduleCount; i++) {
        SendMessageA(g_hwndSchedule, CB_ADDSTRING, 0, (LPARAM)g_schedules[i]);
        if (memcmp(g_schedules[i], g_selectedSchedule, 4) == 0) sel = i;
    }
    if (g_scheduleCount > 0) SendMessageA(g_hwndSchedule, CB_SETCURSEL, (WPARAM)sel, 0);
    g_panelUpdating = false;
}


// =============================================================================
// Group loading: owned payload copy + reference resolution (design §5.4)
// =============================================================================
static BYTE* EmptyRecord()
{
    static BYTE empty[4] = {0, 0, 0, 0};
    return empty;
}

static bool RecField(const BYTE* rec, int len, int offset, int size)
{
    return rec != NULL && offset >= 0 && size >= 0 && offset + size <= len;
}

static void LogUnknownType(int listIdx, BYTE* chunk, int type)
{
    static bool logged[4][256];
    if (listIdx < 0 || listIdx >= 4 || type <= 0 || type > 255) return;
    if (logged[listIdx][type]) return;
    logged[listIdx][type] = true;
    LogAppend("%4.4s:[%d] type%02X Unknown. Doesnt work\r\n",
              (char*)chunk, listIdx + 1, type);
}

static bool IsKnownList1Type(int t)
{
    return t == 0x11;
}

static bool IsKeyframeBindType(int t)
{
    return (t >= 0x21 && t <= 0x2F) || (t >= 0x33 && t <= 0x36) ||
           (t >= 0x59 && t <= 0x5B);
}

static bool IsKnownList2Type(int t)
{
    if (t == 0x01 || t == 0x02 || t == 0x03 || t == 0x06 || t == 0x07 ||
        t == 0x08 || t == 0x09 || t == 0x0A || t == 0x0B || t == 0x0C ||
        t == 0x0F) return true;
    if (t >= 0x10 && t <= 0x13) return true;
    if (t == 0x16 || t == 0x17 || t == 0x18 || t == 0x1E || t == 0x1F) return true;
    if (t >= 0x21 && t <= 0x2F) return true;
    if (t == 0x30 || t == 0x31) return true;
    if (t >= 0x33 && t <= 0x36) return true;
    if (t == 0x3A || t == 0x3B || t == 0x3C) return true;
    if (t == 0x41 || t == 0x44 || t == 0x45 || t == 0x47 || t == 0x49 ||
        t == 0x4F || t == 0x53 || t == 0x55) return true;
    if (t >= 0x59 && t <= 0x5B) return true;
    if (t == 0x67 || t == 0x6A || t == 0x72) return true;
    return false;
}

static bool IsKnownList3Type(int t)
{
    if (t == 0x02 || t == 0x03 || t == 0x05 || t == 0x06 || t == 0x08 || t == 0x09) return true;
    if (t >= 0x0F && t <= 0x21) return true;
    if (t == 0x25 || t == 0x27 || t == 0x28 || t == 0x2C) return true;
    if (t == 0x33 || t == 0x35 || t == 0x36 || t == 0x37 || t == 0x46) return true;
    return false;
}

static bool IsKnownList4Type(int t)
{
    return t == 0x01 || t == 0x04 || t == 0x05 || t == 0x07;
}

static void RememberChildChunk(EffectGroup* g, BYTE* chunk)
{
    for (size_t i = 0; i < g->childChunk.size(); i++) {
        if (g->childChunk[i] == chunk) return;
    }
    if (g->childChunk.size() < MAX_EFFECT_CHILDREN)
        g->childChunk.push_back(chunk);
}

static void ResolveType1(EffectGroup* g, BYTE* rec, int len)
{
    if (RecField(rec, len, 4, 4)) g->groupFlags = *(DWORD*)(rec + 4);
    if (RecField(rec, len, 0x14, 12)) {
        g->anchor[0] = *(float*)(rec + 0x14);
        g->anchor[1] = *(float*)(rec + 0x18);
        g->anchor[2] = *(float*)(rec + 0x1C);
    }
    if (RecField(rec, len, 0x20, 1)) {
        g->extraBytes = rec[0x20] & 0xff;
        g->particleStride = PARTICLE_BASE_BYTES + g->extraBytes;
    }
    if (RecField(rec, len, 0x22, 2)) {
        g->lifetimeSec = (float)(*(WORD*)(rec + 0x22)) / 60.0f;
    }
    if (!RecField(rec, len, 0x21, 1)) return;

    int kind = rec[0x21];
    DWORD elemId = RecField(rec, len, 0x0C, 4) ? *(DWORD*)(rec + 0x0C) : 0;
    int elemType = -1;
    switch (kind) {
    case 0x0B: elemType = 0x1F; break;
    case 0x0E: elemType = 0x21; break;
    case 0x1D: elemType = 0x25; break;
    case 0x3D: return;           // sound: handled by CreateEffectGroup
    case 0x22: return;           // 'dist': no element object
    case 0x24: {                 // AltanaView FUN_0040d790: id 'ring' + kind 0x24
        if (elemId == 0x676E6972u /* 'ring' */) {
            // Dedicated 0x24-byte object (vtable 0x451e5c), constructed with
            // sides=8 and configured later by list2 0x3A (FUN_0040d0f0).
            // It is not backed by an element chunk.
            EffectElement* el = new EffectElementRing();
            el->SetSourceFile(g->file);
            el->Setup(NULL);
            g->element = el;
            return;
        }
        static bool loggedRing = false;
        if (!loggedRing) {
            loggedRing = true;
            LogAppend("%4.4s:[2] type01 kind24 id %4.4s unsupported\r\n",
                      (char*)g->chunk, (char*)&elemId);
        }
        return;
    }
    default: {
        static bool loggedKind[256];
        if (!loggedKind[kind]) {
            loggedKind[kind] = true;
            LogAppend("%4.4s:[2] type01 kind%02X unsupported\r\n", (char*)g->chunk, kind);
        }
        return;
    }
    }

    FFXIFile* used = NULL;
    DATHEAD* sub = FindChunkFallback(g->file, elemId, elemType, &used);
    if (!sub) {
        LogAppend("%4.4s: element ID:%4.4s %02X %02X not found\r\n",
                  (char*)g->chunk, (char*)&elemId, rec[0x20], kind);
        return;
    }
    EffectElement* el = NULL;
    if (kind == 0x0B) el = new EffectElementA();
    else if (kind == 0x0E) el = new EffectElementB();
    else if (kind == 0x1D) el = new EffectElementC();
    if (!el) return;
    el->SetSourceFile(used ? used : g->file);
    el->Setup((BYTE*)sub);
    g->element = el;
}

static void ResolveList2Record(EffectGroup* g, BYTE* rec, int len)
{
    int type = RecType(rec);
    switch (type) {
    case 1:
        ResolveType1(g, rec, len);
        break;
    case 0x1E:
        if (RecField(rec, len, 4, 4)) g->blendFlags = *(DWORD*)(rec + 4);
        break;
    case 0x30:
        if (RecField(rec, len, 4, 4)) g->groundValue = *(float*)(rec + 4);
        break;
    case 0x72:
        // rec+4 plus the runtime external contribution (0 when absent).
        if (RecField(rec, len, 4, 4))
            g->groundValue = *(float*)(rec + 4) + GetAltanaExternalValue(g) * 0.25f;
        break;
    case 0x4F: {
        if (!RecField(rec, len, 8, 4)) break;
        DWORD id = *(DWORD*)(rec + 8);
        FFXIFile* used = NULL;
        DATHEAD* sub = FindChunkFallback(g->file, id, 0x3E, &used);
        BYTE* c = sub ? (BYTE*)sub : NULL;
        *(BYTE**)(rec + 8) = c;
        if (c) g->pointTable = c;
        else LogAppend("%4.4s:[2] type4F point table %4.4s not found\r\n", (char*)g->chunk, (char*)&id);
        break;
    }
    case 0x55: {
        if (!RecField(rec, len, 0x10, 4)) break;
        DWORD id = *(DWORD*)(rec + 0x10);
        FFXIFile* used = NULL;
        DATHEAD* sub = FindChunkFallback(g->file, id, 0x20, &used);
        BYTE* c = sub ? (BYTE*)sub : NULL;
        if (!c) {
            LogAppend("%4.4s:[2] type55 texture %4.4s not found\r\n", (char*)g->chunk, (char*)&id);
            break;
        }
        FFXIFile* texFile = used ? used : g->file;
        ChunkView texView = GetChunkView(c, texFile);
        if (!texView.IsValid() || texView.size < 0x21) {
            LogAppend("%4.4s:[2] type55 texture %4.4s truncated\r\n", (char*)g->chunk, (char*)&id);
            break;
        }
        BYTE* payload = c + 0x10;
        size_t payloadBytes = texView.size - 0x10u;
        GfxTexture* tex = FindCachedTexture(payload + 1);
        if (!tex) {
            if (RegisterTextureChunk(payload, payloadBytes))
                tex = FindCachedTexture(payload + 1);
        }
        if (tex) g->overrideTex = tex;
        else LogAppend("%4.4s:[2] type55 texture %4.4s could not be registered\r\n", (char*)g->chunk, (char*)&id);
        break;
    }
    case 0x3A: {
        // AltanaView FUN_0040d790 (0x40db15): element vtable+4 with rec+4
        // pushed as the argument (ring: FUN_0040d0f0; ElementA/B/C: empty
        // FUN_00428130). Palladium skips the call when no element exists.
        if (g->element && RecField(rec, len, 4, 0x21)) {
            g->element->ElementCommand((DWORD)(UINT_PTR)(rec + 4));
        }
        break;
    }
    case 0x44:
    case 0x53:
    case 0x6A:
    case 0x3C: {
        if (!RecField(rec, len, 8, 4)) break;
        DWORD id = *(DWORD*)(rec + 8);
        DATHEAD* sub = g->file ? g->file->FindChunk(id, 5) : NULL;
        BYTE* c = sub ? (BYTE*)sub : NULL;
        *(BYTE**)(rec + 8) = c;
        if (c) RememberChildChunk(g, c);
        break;
    }
    default:
        if (IsKeyframeBindType(type)) {
            if (!RecField(rec, len, 8, 4)) break;
            DWORD id = *(DWORD*)(rec + 8);
            DATHEAD* sub = g->file ? g->file->FindChunk(id, 0x19) : NULL;
            *(BYTE**)(rec + 8) = sub ? (BYTE*)sub + 0x10 : NULL;
        }
        break;
    }
}

static void ResolveList4Record(EffectGroup* g, BYTE* rec, int len)
{
    int type = RecType(rec);
    if (type == 0x01) {
        if (!RecField(rec, len, 8, 4)) return;
        DWORD id = *(DWORD*)(rec + 8);
        DATHEAD* sub = g->file ? g->file->FindChunk(id, 5) : NULL;
        BYTE* c = sub ? (BYTE*)sub : NULL;
        *(BYTE**)(rec + 8) = c;
        if (c) RememberChildChunk(g, c);
    } else if (type == 0x05) {
        // AltanaView FUN_0040d790: list4 0x05 sets group+0x5e; expired
        // particles are then kept instead of removed in FUN_0040e0b0.
        g->persistParticles = true;
    }
    // 0x04 / 0x07: ignored
}

EffectGroup* CreateChildGroupFromChunk(EffectGroup* parent, BYTE* chunk,
                                       float durationOverride, bool dormant)
{
    if (!parent || !chunk) return NULL;
    if (parent->depth + 1 > 8) {
        static bool loggedDepth = false;
        if (!loggedDepth) {
            loggedDepth = true;
            LogAppend("%4.4s: child group depth limit exceeded, skipping\r\n", (char*)parent->chunk);
        }
        return NULL;
    }
    if (parent->children.size() >= MAX_EFFECT_CHILDREN) {
        static bool loggedCount = false;
        if (!loggedCount) {
            loggedCount = true;
            LogAppend("%4.4s: child group limit (%d) exceeded, skipping\r\n",
                      (char*)parent->chunk, MAX_EFFECT_CHILDREN);
        }
        return NULL;
    }
    EffectGroup* child = new EffectGroup();
    child->depth = parent->depth + 1;
    child->runContext = parent->runContext;
    // Set before loading so dormant children skip loader transform init.
    child->transformFromParent = dormant;
    // AltanaView FUN_0040d5a0 param_3 sets both +0x50/+0x58: list2
    // 0x44/0x53/0x6A children receive the parent particle lifetimeSec, while
    // list4 0x01 / list2 0x3C children are created dormant (+0x58 = -4.0,
    // +0x5c/+0x5d = 1) and only run via FUN_0040e600.
    child->durationSec = dormant ? 0.0f : durationOverride;
    DWORD id = *(DWORD*)chunk;
    if (!LoadEffectGroup(child, parent->file, (int)id)) {
        DestroyEffectGroup(child);
        return NULL;
    }
    if (dormant) {
        child->transformFromParent = true; // AltanaView +0x5d = 1
        child->noAutoEnd = true;           // AltanaView +0x5c = 1
        child->spawnTimerSec = 0.0f;
        child->spawnNextSec = -4.0f;       // AltanaView +0x58 = -4.0
    } else {
        // AltanaView F-09: child+0x5c = parent+0x5e (list4 0x05).
        child->noAutoEnd = parent->persistParticles;
    }
    parent->children.push_back(child);
    return child;
}

static void CreateChildFromRecord(EffectGroup* g, BYTE* rec, int len)
{
    if (!RecField(rec, len, 8, 4)) return;
    BYTE* childChunkPtr = *(BYTE**)(rec + 8);
    EffectGroup* child = childChunkPtr
        ? CreateChildGroupFromChunk(g, childChunkPtr, 0.0f, true)
        : NULL;
    *(EffectGroup**)(rec + 8) = child;
}

enum { PASS_SCAN = 0, PASS_RESOLVE = 1, PASS_CHILDREN = 2 };

static void VisitRecord(int pass, int listIdx, EffectGroup* g, BYTE* rec, int len)
{
    int type = RecType(rec);
    if (pass == PASS_SCAN) {
        bool known = true;
        if (listIdx == 0) known = IsKnownList1Type(type);
        else if (listIdx == 1) known = IsKnownList2Type(type);
        else if (listIdx == 2) known = IsKnownList3Type(type);
        else if (listIdx == 3) known = IsKnownList4Type(type);
        if (!known) LogUnknownType(listIdx, g->chunk, type);
        return;
    }
    if (listIdx == 1) {
        if (pass == PASS_RESOLVE) ResolveList2Record(g, rec, len);
        else if (pass == PASS_CHILDREN && type == 0x3C) CreateChildFromRecord(g, rec, len);
    } else if (listIdx == 3) {
        if (pass == PASS_RESOLVE) ResolveList4Record(g, rec, len);
        else if (pass == PASS_CHILDREN && type == 0x01) CreateChildFromRecord(g, rec, len);
    }
}

static void WalkList(EffectGroup* g, int listIdx, int pass)
{
    if (!g || !g->payloadCopy || listIdx < 0 || listIdx >= 4) return;
    BYTE* start = g->list[listIdx];
    if (!start || start == EmptyRecord()) return;
    BYTE* end = g->payloadCopy + g->payloadSize;
    BYTE* p = start;
    while (p + 4 <= end && RecType(p) != 0) {
        int len = RecLen(p);
        if (len <= 0 || p + len > end) break;
        VisitRecord(pass, listIdx, g, p, len);
        const BYTE* next = p;
        if (!AdvanceRecord(&next, start, end)) break;
        p = (BYTE*)next;
    }
}

// Build an owned copy of the group payload and resolve its references
// (design §5.4: copy -> resolve -> child groups / particle buffer).
BOOL ParseEffectGroupChunk(EffectGroup* g, BYTE* chunk)
{
    if (!g || !chunk) return FALSE;

    ChunkView view = GetChunkView(chunk, g->file);
    if (!view.IsValid() || view.size <= 0x90) return FALSE;
    DWORD chunkSize = (DWORD)view.size;

    g->chunk = chunk;
    g->headerFlags = *(const DWORD*)(chunk + 0x10);
    g->payloadSize = chunkSize - 0x90;
    g->payloadCopy = new BYTE[g->payloadSize];
    memcpy(g->payloadCopy, chunk + 0x90, g->payloadSize);

    for (int i = 0; i < 4; i++) {
        DWORD off = *(DWORD*)(chunk + 0x80 + i * 4);
        BYTE* p = RemapPayloadOffset(g->payloadCopy, g->payloadSize, off);
        g->list[i] = p ? p : EmptyRecord();
    }

    g->spawnPeriodSec = (float)((int)*(WORD*)(chunk + 0x76) + 1) / 60.0f;
    g->spawnCount = (int)(BYTE)chunk[0x78] + 1;
    g->flag79 = (chunk[0x79] == 0x10);
    g->particleStride = PARTICLE_BASE_BYTES;

    // unknown record types are logged once per list/type (all lists)
    for (int i = 0; i < 4; i++) WalkList(g, i, PASS_SCAN);

    // resolve IDs stored in list2 / list4 records (writes into payloadCopy)
    WalkList(g, 1, PASS_RESOLVE);
    WalkList(g, 3, PASS_RESOLVE);

    // spawn child groups for list2 0x3C and list4 0x01
    WalkList(g, 1, PASS_CHILDREN);
    WalkList(g, 3, PASS_CHILDREN);

    // AltanaView +0x5c = (chunk[0x79] == 0x10), cleared when lifetime == 0.
    if (g->lifetimeSec == 0.0f) g->flag79 = false;
    g->noAutoEnd = g->flag79;

    // AltanaView FUN_0040e580: loader/build transform initialization.
    InitGroupTransform(g);

    // particle buffer is allocated lazily on the first spawn (layout only)
    g->spawnTimerSec = g->durationSec; // group+0x50
    g->spawnNextSec = g->durationSec;  // group+0x58
    g->particles.Reset(g->particleStride);
    return TRUE;
}

// find type-5 chunk and parse it into a group object
BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id)
{
    if (!g || !file || !file->pdat || file->dwSize < 16) return FALSE;
    DATHEAD* chunk = file->FindChunk((DWORD)id, 5);
    if (!chunk) return FALSE;
    g->file = file;
    g->id = (DWORD)id;
    return ParseEffectGroupChunk(g, (BYTE*)chunk);
}

// timeline command 2 -- create effect group (type-5 chunk)
void CreateEffectGroup(Effect* e, int duration, int id)
{
    if (!e || e->groups.size() >= MAX_EFFECT_CHILDREN) return;
    EffectGroup* g = new EffectGroup();
    g->durationSec = (float)duration / 60.0f;
    g->runContext = e;
    e->groups.push_back(g);
    LoadEffectGroup(g, e->file, id);

    // Groups can also carry a sound via a list2 type-1 record with kind 0x3d
    // (e.g. 2944 ファイア gs00, 2821 ホーリー g0s0).
    if (!g->chunk || !g->payloadCopy || !g->list[1] || g->list[1] == EmptyRecord()) return;
    BYTE* start = g->list[1];
    BYTE* end = g->payloadCopy + g->payloadSize;
    BYTE* p = start;
    while (p + 4 <= end && RecType(p) != 0) {
        int type = RecType(p);
        int len = RecLen(p);
        if (len <= 0 || p + len > end) break;
        if (type == 1 && RecField(p, len, 0x21, 1) && RecField(p, len, 0x22, 2) && p[0x21] == 0x3d) {
            SpawnSoundElement(e, (int)*(WORD*)(p + 0x22), *(DWORD*)(p + 0x0c));
        }
        const BYTE* next = p;
        if (!AdvanceRecord(&next, start, end)) break;
        p = (BYTE*)next;
    }
}
