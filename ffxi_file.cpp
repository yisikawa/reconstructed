#include "palladium.h"

char g_ffxiDir[512];
FFXIFile g_effectFile;
FFXIFile g_sharedFile;           // ROM\0\0.DAT (shared common effect chunks)
bool     g_sharedReady = false;

// -----------------------------------------------------------------------------
// FFXI install folder (old_src/ffxi.cpp). DAT files are opened by relative
// path from effect_renew.txt via FFXIFile::LoadDirect.
// -----------------------------------------------------------------------------
void InitFFXIDataFolder(void)
{
    HKEY hKey;
    g_ffxiDir[0] = '\0';
    if (ERROR_SUCCESS == RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\PlayOnline\\InstallFolder", 0, KEY_READ, &hKey)) {
        DWORD dwData = sizeof(g_ffxiDir);
        DWORD dwType = REG_SZ;
        RegQueryValueExA(hKey, "0001", NULL, &dwType, (LPBYTE)g_ffxiDir, &dwData);
        RegCloseKey(hKey);
    }
    if (!g_ffxiDir[0]) {
        MessageBoxA(NULL,
            "FinalFantasyXIのインストールしてる形跡ないよ？\n場所わかんないからFFXIフォルダにこれ置いて実行してね。",
            "隊長！！FFXI発見成りませんでした！！", MB_OK);
        GetCurrentDirectoryA(sizeof(g_ffxiDir), g_ffxiDir);
    }
    int len = lstrlenA(g_ffxiDir);
    if (len > 0 && g_ffxiDir[len - 1] != '\\') {
        lstrcatA(g_ffxiDir, "\\");
    }
}

// Shared common effect chunks (ROM\0\0.DAT): fallback for mdam / hit* / etc.
void InitSharedFile(void)
{
    g_sharedReady = g_sharedFile.LoadDirect("ROM\\0\\0.DAT");
}

bool FFXIFile::LoadFile()
{
    pData = NULL;
    if (pdat) { delete[] pdat; pdat = NULL; }
    dwSize = 0;
    pData = NULL;

    HANDLE hFile = CreateFileA(filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    DWORD size = GetFileSize(hFile, NULL);
    dwSize = size;
    pdat = new BYTE[size];
    DWORD read = 0;
    ReadFile(hFile, pdat, dwSize, &read, NULL);

    FILETIME ftLocal, ftLocal2;
    GetFileTime(hFile, NULL, NULL, &ftLocal);
    FileTimeToLocalFileTime(&ftLocal, &ftLocal2);
    FileTimeToSystemTime(&ftLocal2, &filetime);
    CloseHandle(hFile);
    return true;
}

// Load a DAT specified as a path relative to the FFXI folder (e.g. ROM\10\9.DAT)
bool FFXIFile::LoadDirect(const char* relPath)
{
    dwSize = 0;
    if (pdat) { delete[] pdat; pdat = NULL; }
    pData = NULL;
    lstrcpynA(filename, g_ffxiDir, sizeof(filename));
    if (lstrlenA(filename) + lstrlenA(relPath) >= (int)sizeof(filename)) return false;
    lstrcatA(filename, relPath);
    return LoadFile();
}

// walk FFXI DAT chunk chain (DATHEAD: id, type:7, next:19, ...)
DATHEAD* FFXIFile::FindChunk(DWORD id, int type)
{
    if (!pdat) return NULL;
    BYTE* p = pdat;
    while (p) {
        DATHEAD* h = (DATHEAD*)p;
        if (h->id == id) {
            if (type < 0 || (int)(h->type & 0x7f) == type) return h;
        }
        DWORD flags = *(DWORD*)(p + 4);
        DWORD next = (flags >> 7) & 0x7ffff;
        if (next == 0) return NULL;
        p += next * 16;
        if (p >= pdat + dwSize) return NULL;
    }
    return NULL;
}

// Search primary DAT first, then the shared ROM\0\0.DAT for missing chunks
// (e.g. 2801 ケアル's mdam sub-effect).
DATHEAD* FindChunkFallback(FFXIFile* primary, DWORD id, int type, FFXIFile** usedFile)
{
    if (usedFile) *usedFile = primary;
    if (primary) {
        DATHEAD* h = primary->FindChunk(id, type);
        if (h) return h;
    }
    if (g_sharedReady && primary != &g_sharedFile) {
        DATHEAD* h = g_sharedFile.FindChunk(id, type);
        if (h) {
            if (usedFile) *usedFile = &g_sharedFile;
            return h;
        }
    }
    return NULL;
}

static BYTE AsciiLowerByte(BYTE c)
{
    return (c >= 'A' && c <= 'Z') ? (BYTE)(c + ('a' - 'A')) : c;
}

// AltanaView FUN_004059a0 lowercases the 16-byte texture ID before lookup.
bool EqualId16NoCase(const void* a, const void* b)
{
    if (!a || !b) return false;
    const BYTE* pa = (const BYTE*)a;
    const BYTE* pb = (const BYTE*)b;
    for (int i = 0; i < 16; i++) {
        if (AsciiLowerByte(pa[i]) != AsciiLowerByte(pb[i])) return false;
    }
    return true;
}

// Find a type 0x20 image chunk by its 16-byte texture ID (chunk+0x11).
// Returns the chunk payload (chunk+0x10) or NULL. Matches AltanaView
// FUN_004059a0, which resolves ElementA/B/C textures by name from the DAT
// context the element chunk came from (including the shared ROM\0\0.DAT).
BYTE* FindTextureChunkById16(FFXIFile* file, const void* id16)
{
    if (!file || !file->pdat || !id16) return NULL;
    const BYTE* want = (const BYTE*)id16;
    bool allZero = true;
    for (int i = 0; i < 16; i++) {
        if (want[i] != 0) { allZero = false; break; }
    }
    if (allZero) return NULL;

    BYTE* p = file->pdat;
    BYTE* end = file->pdat + file->dwSize;
    while (p + 16 <= end) {
        DWORD flags = *(DWORD*)(p + 4);
        if ((flags & 0x7f) == 0x20 && EqualId16NoCase(p + 0x11, id16)) {
            return p + 0x10;
        }
        DWORD next = (flags >> 7) & 0x7ffff;
        if (next == 0) break;
        BYTE* np = p + next * 16;
        if (np <= p || np + 16 > end) break;
        p = np;
    }
    return NULL;
}
