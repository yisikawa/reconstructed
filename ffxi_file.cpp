#include "palladium.h"

char g_ffxiDir[512];
FFXIFile g_effectFile;

// -----------------------------------------------------------------------------
// FFXI install folder / VTABLE.FTAB LE lookups (old_src/ffxi.cpp, ffxitool5
// version supports ROM1..ROM5)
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

// -- fastcall in the original (dwV in EDI), normal signature here.
// ffxitool5 supports ROM1..ROM5 (old_src/ffxi.cpp only had ROM1..3).
static DWORD _GetFileNameFromIDsub(DWORD dwV, DWORD dwID)
{
    if (dwV == 0 || dwV > 5) return 0;

    HANDLE hFile;
    char fname[512];
    DWORD dwRead;
    BYTE v;
    WORD f;

    lstrcpyA(fname, g_ffxiDir);
    if (dwV == 1) lstrcatA(fname, "VTABLE.DAT");
    else          wsprintfA(fname, "%sROM%d\\VTABLE%d.DAT", g_ffxiDir, dwV, dwV);

    hFile = CreateFileA(fname, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;
    DWORD dwSize = GetFileSize(hFile, NULL);
    SetFilePointer(hFile, dwID, NULL, FILE_BEGIN);
    ReadFile(hFile, &v, 1, &dwRead, NULL);
    CloseHandle(hFile);
    if (dwRead != 1) return 0;
    if (dwID >= dwSize) return 0;
    if (v == 0) return 0;

    lstrcpyA(fname, g_ffxiDir);
    if (dwV == 1) lstrcatA(fname, "FTABLE.DAT");
    else          wsprintfA(fname, "%sROM%d\\FTABLE%d.DAT", g_ffxiDir, dwV, dwV);

    hFile = CreateFileA(fname, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return 0;
    SetFilePointer(hFile, dwID * 2, NULL, FILE_BEGIN);
    ReadFile(hFile, &f, 2, &dwRead, NULL);
    CloseHandle(hFile);
    if (dwRead != 2) return 0;
    return (DWORD)MAKELONG(f, v);
}

DWORD GetFIDFromID(DWORD dwID)
{
    // Binary tries version 5,4,3,2,1 (old_src did 3,2,1)
    for (DWORD v = 5; v >= 1; --v) {
        DWORD id = _GetFileNameFromIDsub(v, dwID);
        if (id != 0) return id;
    }
    return 0;
}

BOOL GetFileNameFromID(LPSTR filename, DWORD dwID)
{
    DWORD id = GetFIDFromID(dwID);
    if (id == 0) return FALSE;
    DWORD no = LOWORD(id);
    WORD  ver = HIWORD(id);
    if (ver == 1) wsprintfA(filename, "%sROM\\%d\\%d.DAT",   g_ffxiDir, no / 0x80, no % 0x80);
    else          wsprintfA(filename, "%sROM%d\\%d\\%d.DAT", g_ffxiDir, ver, no / 0x80, no % 0x80);
    return TRUE;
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

bool FFXIFile::Load(DWORD fno)
{
    dwSize = 0;
    if (pdat) { delete[] pdat; pdat = NULL; }
    pData = NULL;
    if (!GetFileNameFromID(filename, fno)) return false;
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
