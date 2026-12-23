#include "palladium.h"

char g_debugLog[4096];
static const float RAND_SCALE = 3.0518509e-05f;

// Convert UTF-8 to ANSI (CP932/CP_ACP). On failure dst is left untouched.
bool Utf8ToAnsi(const char* src, char* dst, int cbDst)
{
    wchar_t wname[256];
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, wname,
                            (int)(sizeof(wname) / sizeof(wname[0]))) <= 0)
        return false;
    return WideCharToMultiByte(CP_ACP, 0, wname, -1, dst, cbDst, NULL, NULL) > 0;
}

// -----------------------------------------------------------------------------
// Small utilities
// -----------------------------------------------------------------------------
float Rand01()
{
    return (float)rand() * RAND_SCALE;
}

void DebugPrintf(LPCSTR fmt, ...)
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    wvsprintfA(buf, fmt, ap);
    va_end(ap);
    int len = lstrlenA(buf);
    if (len > 0 && buf[len - 1] != '\n') lstrcatA(buf, "\r\n");
    OutputDebugStringA(buf);
}

void LogAppend(const char* fmt, ...)
{
    int len = lstrlenA(g_debugLog);
    if (len >= (int)sizeof(g_debugLog) - 2) return;
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(g_debugLog + len, sizeof(g_debugLog) - len - 1, fmt, ap);
    va_end(ap);
    g_debugLog[sizeof(g_debugLog) - 1] = '\0';
}

// channel-wise ARGB multiply with /128 saturation
DWORD MulColorARGB(DWORD a, DWORD b)
{
    DWORD blue  = ((a & 0xff) * (b & 0xff)) >> 7;
    if (blue > 0xff) blue = 0xff;
    DWORD green = (((a >> 8) & 0xff) * ((b >> 8) & 0xff)) >> 7;
    if (green > 0xff) green = 0xff;
    DWORD red   = (((a >> 16) & 0xff) * ((b >> 16) & 0xff)) >> 7;
    if (red > 0xff) red = 0xff;
    DWORD alpha = (((a >> 24) & 0xff) * ((b >> 24) & 0xff)) >> 7;
    if (alpha > 0xff) alpha = 0xff;
    return (alpha << 24) | (red << 16) | (green << 8) | blue;
}

// piecewise linear keyframe interpolation. Table is float pairs
// (time, value) terminated by time == 1.0f.
float InterpKeyframe(const float* key, float t)
{
    if (t <= 1.0f) {
        if (t < 0.0f) t = 0.0f;
    } else {
        t = 1.0f;
    }
    const float* p = key;
    const float* prev = key + 1;
    float first = *p;
    while (first != 1.0f) {
        if (t == *p) break;
        if (*p <= t && t <= p[2]) {
            return (t - *p) * (p[3] - *prev) / (p[2] - *p) + *prev;
        }
        prev = p + 3;
        p += 2;
        first = *p;
    }
    return *prev;
}
