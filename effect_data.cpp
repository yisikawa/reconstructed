#include "palladium.h"
#include "sound.h"
#include "effect_elements.h"

Effect* g_pEffect = NULL;
char g_schedules[MAX_SCHEDULES][5];
int  g_scheduleCount = 0;
char g_selectedSchedule[5] = "";

// =============================================================================
// Effect parsing / particle system / rendering
// =============================================================================
static void ClearParticles(EffectGroup* g)
{
    for (int i = 0; i < g->particleCount; i++) {
        delete g->particles[i];
        g->particles[i] = NULL;
    }
    g->particleCount = 0;
}

// free particles and element object of a group
BOOL FreeGroupData(EffectGroup* g)
{
    ClearParticles(g);
    if (g->element) {
        g->element->ReleaseChild();
        delete g->element;
        g->element = NULL;
    }
    return TRUE;
}

// recursive effect free
BOOL FreeEffect(Effect* e)
{
    if (e->groupCount > 0) {
        for (int i = 0; i < e->groupCount; i++) {
            EffectGroup* g = e->groups[i];
            if (g) { FreeGroupData(g); delete g; }
            e->groups[i] = NULL;
        }
    }
    e->groupCount = 0;

    if (e->subCount > 0) {
        for (int i = 0; i < e->subCount; i++) {
            Effect* sub = e->subEffects[i];
            if (sub) { FreeEffect(sub); delete sub; }
            e->subEffects[i] = NULL;
        }
    }
    e->subCount = 0;

    if (e->soundCount > 0) {
        for (int i = 0; i < e->soundCount; i++) {
            SoundElement* s = e->sounds[i];
            if (s) {
                if (s->wave) { s->wave->CrearImg(); delete s->wave; s->wave = NULL; }
                delete s;
            }
            e->sounds[i] = NULL;
        }
    }
    e->soundCount = 0;
    e->mainChunk = NULL;
    return TRUE;
}

// initialize Effect from the 'main' chunk header
BOOL SetupMainChunk(Effect* e, BYTE* chunk)
{
    e->mainChunk = chunk;
    e->table04   = chunk + *(DWORD*)(chunk + 0x20);
    e->timeline  = chunk + *(DWORD*)(chunk + 0x24);
    e->table0c   = chunk + *(DWORD*)(chunk + 0x28);
    e->mainValue = *(int*)(chunk + 0x2c);
    e->eventTime = 0;
    e->frame     = 0;
    e->groupCount = 0;
    e->subCount   = 0;
    e->soundCount = 0;
    return TRUE;
}

// find chunk type 7 with the given 4CC id (WinMain passes 'main')
BOOL FindMainChunk(Effect* e, FFXIFile* file, DWORD id)
{
    if (!file->pdat || file->dwSize == 0) return FALSE;
    BYTE* p = file->pdat;
    DWORD flags = *(DWORD*)(p + 4);
    DWORD next = (flags >> 7) & 0x7ffff;
    if (next == 0 || file->dwSize < next * 16 || (flags & 0x7f) != 1) return FALSE;

    file->pData = p;
    while (true) {
        DWORD chunkFlags = *(DWORD*)(p + 4);
        DWORD chunkId = *(DWORD*)p;
        if ((chunkFlags & 0x7f) == 7 && chunkId == id) {
            e->file = file;
            return SetupMainChunk(e, p);
        }
        if (!file->pData) return FALSE;
        DWORD nxt = (*(DWORD*)(file->pData + 4) >> 7) & 0x7ffff;
        if (nxt == 0) return FALSE;
        BYTE* p2 = file->pData + nxt * 16;
        if (p2 >= file->pdat + file->dwSize) return FALSE;
        file->pData = p2;
        p = p2;
    }
}

void SpawnSubEffect(Effect* e, int param, int id)
{
    (void)param;
    if (!e || e->subCount >= MAX_EFFECT_CHILDREN) return;
    Effect* sub = new Effect();
    ZeroMemory(sub, sizeof(Effect));
    e->subEffects[e->subCount++] = sub;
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
    BYTE* pdat = file->pdat;
    BYTE* end  = pdat + file->dwSize;
    BYTE* p = pdat;
    while (p + 16 <= end) {
        DWORD flags = *(DWORD*)(p + 4);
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
        BYTE* p2 = p + nxt * 16;
        if (p2 <= p || p2 >= end) break;
        p = p2;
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
    int pick = -1;
    for (int i = 0; i < g_scheduleCount && pick < 0; i++)
        if (IsTargetScheduleName(g_schedules[i])) pick = i;
    for (int i = 0; i < g_scheduleCount && pick < 0; i++)
        if (memcmp(g_schedules[i], "main", 4) == 0) pick = i;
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


// find type-5 chunk and parse it into a group object
BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id);

// parse the 4 subchunk lists of a type-5 effect group chunk
BOOL ParseEffectGroupChunk(EffectGroup* g, BYTE* chunk)
{
    g->chunk = chunk;
    g->list1 = chunk + *(DWORD*)(chunk + 0x80);
    g->list2 = chunk + *(DWORD*)(chunk + 0x84);
    g->list3 = chunk + *(DWORD*)(chunk + 0x88);
    g->list4 = chunk + *(DWORD*)(chunk + 0x8c);
    g->curFrame = 0;
    g->particleLife = 0;
    g->element = NULL;
    g->particleCount = 0;
    g->spawnCounter = 0;
    ZeroMemory(g->table1, sizeof(g->table1));
    ZeroMemory(g->table2, sizeof(g->table2));
    ZeroMemory(g->table3, sizeof(g->table3));
    ZeroMemory(g->table4, sizeof(g->table4));
    ZeroMemory(g->table5, sizeof(g->table5));

    // ---- list 1 (table1) ----
    BYTE* p = g->list1;
    int type = (int)*p;
    g->table1[type] = p;
    p += (p[1] & 0x1f) * 4;
    if (type != 0) {
        do {
            LogAppend("%4.4s:[1] type%02X Unknown. Doesnt work\r\n", (char*)g->chunk, type);
            type = (int)*p;
            g->table1[type] = p;
            p += (p[1] & 0x1f) * 4;
        } while (type != 0);
    }

    // ---- list 2 (table2 + elements + animation channels) ----
    p = g->list2;
    type = (int)*p;
    g->table2[type] = p;
    while (type != 0) {
        if (type == 1) {
            BYTE* rec = p;
            int kind = (int)rec[0x21];
            DATHEAD* sub = NULL;
            if (kind == 0x0b) {
                FFXIFile* used = NULL;
                sub = FindChunkFallback(g->file, *(DWORD*)(rec + 0x0c), 0x1f, &used);
                if (sub) {
                    EffectElementA* el = new EffectElementA();
                    g->element = el;
                    el->SetSourceFile(used ? used : g->file);
                    el->Setup((BYTE*)sub);
                }
            } else if (kind == 0x0e) {
                FFXIFile* used = NULL;
                sub = FindChunkFallback(g->file, *(DWORD*)(rec + 0x0c), 0x21, &used);
                if (sub) {
                    EffectElementB* el = new EffectElementB();
                    g->element = el;
                    el->SetSourceFile(used ? used : g->file);
                    el->Setup((BYTE*)sub);
                }
            } else if (kind == 0x1d) {
                FFXIFile* used = NULL;
                sub = FindChunkFallback(g->file, *(DWORD*)(rec + 0x0c), 0x25, &used);
                if (sub) {
                    EffectElementC* el = new EffectElementC();
                    g->element = el;
                    el->SetSourceFile(used ? used : g->file);
                    el->Setup((BYTE*)sub);
                }
            }
            // kind 0x3d: sound-group entry (e.g. 2944 ファイア gs00); the
            // referenced type-0x3d chunk is played by CreateEffectGroup.
            if (!g->element && kind != 0x3d) {
                DebugPrintf("not found ID:%4.4s %02X %02X :: %d %d %d",
                    (char*)(rec + 0x0c), rec[0x20], rec[0x21],
                    *(short*)(rec + 4), *(short*)(rec + 6), *(short*)(rec + 8));
                LogAppend("%4.4s: not found ID:%4.4s %02X %02X :: %d %d %d\r\n",
                    (char*)g->chunk, (char*)(rec + 0x0c), rec[0x20], rec[0x21],
                    *(short*)(rec + 4), *(short*)(rec + 6), *(short*)(rec + 8));
            } else if (g->element) {
                DebugPrintf("    found ID:%4.4s %02X %02X :: %d %d %d",
                    (char*)(rec + 0x0c), rec[0x20], rec[0x21],
                    *(short*)(rec + 4), *(short*)(rec + 6), *(short*)(rec + 8));
            }
            g->particleLife = (int)*(WORD*)(rec + 0x22);
        } else if ((type >= 0x21 && type <= 0x2f) || (type >= 0x33 && type <= 0x36) || type == 0x39) {
            DATHEAD* sub = g->file->FindChunk(*(DWORD*)(p + 8), 0x19);
            if (sub) g->table5[type] = (BYTE*)sub + 0x10;
        }

        // allowed types check (second switch)
        BOOL allowed =
            (type == 1 || type == 2 || type == 3 || type == 6 || type == 7 || type == 8 ||
             type == 9 || type == 10 || type == 0x0b || type == 0x0c || type == 0x0f ||
             (type >= 0x10 && type <= 0x13) || type == 0x16 || type == 0x1e || type == 0x1f ||
             (type >= 0x21 && type <= 0x2f) || type == 0x41);
        if (!allowed) {
            LogAppend("%4.4s:[2] type%02X Unknown. Doesnt work\r\n", (char*)g->chunk, type);
        }

        p += (p[1] & 0x1f) * 4;
        type = (int)*p;
        g->table2[type] = p;
    }

    // ---- list 3 (table3) ----
    p = g->list3;
    type = (int)*p;
    g->table3[type] = p;
    p += (p[1] & 0x1f) * 4;
    while (type != 0) {
        BOOL allowed =
            (type == 2 || type == 5 || type == 8 ||
             (type >= 0x0f && type <= 0x1d) || type == 0x27 || type == 0x28);
        if (!allowed) {
            LogAppend("%4.4s:[3] type%02X Unknown. Doesnt work\r\n", (char*)g->chunk, type);
        }
        type = (int)*p;
        g->table3[type] = p;
        p += (p[1] & 0x1f) * 4;
    }

    // ---- list 4 (table4): all types reported unknown by original ----
    p = g->list4;
    type = (int)*p;
    g->table4[type] = p;
    p += (p[1] & 0x1f) * 4;
    while (type != 0) {
        LogAppend("%4.4s:[4] type%02X Unknown. Doesnt work\r\n", (char*)g->chunk, type);
        type = (int)*p;
        g->table4[type] = p;
        p += (p[1] & 0x1f) * 4;
    }
    return TRUE;
}

BOOL LoadEffectGroup(EffectGroup* g, FFXIFile* file, int id)
{
    if (!file->pdat || file->dwSize == 0) return FALSE;
    DWORD flags = *(DWORD*)(file->pdat + 4);
    if (((flags & 0x7f) != 1) || (((flags >> 7) & 0x7ffff) == 0) ||
        (((flags >> 7) & 0x7ffff) * 16 > file->dwSize)) return FALSE;
    DATHEAD* chunk = file->FindChunk((DWORD)id, 5);
    if (!chunk) return FALSE;
    g->file = file;
    return ParseEffectGroupChunk(g, (BYTE*)chunk);
}

// timeline command 2 -- create effect group (type-5 chunk)
void CreateEffectGroup(Effect* e, int duration, int id)
{
    EffectGroup* g = new EffectGroup();
    ZeroMemory(g, sizeof(EffectGroup));
    g->duration = duration;
    e->groups[e->groupCount++] = g;
    LoadEffectGroup(g, e->file, id);

    // Groups can also carry a sound via a list2 type-1 record with kind 0x3d
    // (e.g. 2944 ファイア gs00, 2821 ホーリー g0s0).
    if (g->chunk && g->list2 && *g->list2 != '\0') {
        BYTE* p = g->list2;
        int type = (int)*p;
        while (type != 0) {
            if (type == 1 && p[0x21] == 0x3d) {
                SpawnSoundElement(e, (int)*(WORD*)(p + 0x22), *(DWORD*)(p + 0x0c));
            }
            int step = (p[1] & 0x1f) * 4;
            if (step <= 0) break;
            p += step;
            type = (int)*p;
        }
    }
}
