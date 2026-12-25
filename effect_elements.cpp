#include "palladium.h"
#include "effect_elements.h"
#include "effect_channel.h"

void EffectElement::SwapRedBlue(DWORD c)
{
    m_color = ((c >> 16) & 0xff) | ((c & 0xff) << 16) | (c & 0xff00) | (m_color & 0xff000000);
}
void EffectElement::SetAlpha(float f) { m_color = (m_color & 0x00ffffff) | (((DWORD)(int)(f * 255.0f) & 0xff) << 24); }
void EffectElement::SetBlue(float f)  { m_color = (m_color & 0xffffff00) | ((DWORD)(int)(f * 255.0f) & 0xff); }
void EffectElement::SetGreen(float f) { m_color = (m_color & 0xffff00ff) | (((DWORD)(int)(f * 255.0f) & 0xff) << 8); }
void EffectElement::SetRed(float f)   { m_color = (m_color & 0xff00ffff) | (((DWORD)(int)(f * 255.0f) & 0xff) << 16); }

BOOL EffectElementA::Setup(BYTE* chunk)
{
    m_field28 = *(DWORD*)(chunk + 0x10);
    m_numTex = (int)*(signed char*)(chunk + 0x14);
    m_numGroups = (int)*(signed char*)(chunk + 0x15);
    m_vertexCount = (int)*(short*)(chunk + 0x16) * 3;

    int sum = 0;
    for (int i = 0; i < 4; i++) {
        if (m_numTex + m_numGroups <= i) break;
        short c = *(short*)(chunk + 0x16 + i * 2);
        sum += c;
        m_counts[i] = (int)c;
    }
    if (m_vertexCount != sum * 3) {
        LogAppend("%4.4s: data missmatch. l=%d tnum=%d colnum=%d numVer=%d \r\n",
                  (char*)chunk, m_field28, m_numTex, m_numGroups, m_vertexCount);
    }

    int local_c = 0x1e;
    for (int i = 0; i < m_numTex && i < 8; i++) {
        if (i == 0) { /* keep local_c start */ }
        m_textures[i] = FindCachedTexture(chunk + local_c);
        local_c += 0x10;
    }
    m_vertices = (D3DTEXVERTEX*)(chunk + local_c);

    int totalBytes = m_vertexCount * 0x24;
    if (SUCCEEDED(g_pD3DDevice->CreateVertexBuffer(totalBytes, 0, D3DFVF_TEXVERTEX, D3DPOOL_MANAGED, &m_pVB, NULL))) {
        void* pData = NULL;
        if (SUCCEEDED(m_pVB->Lock(0, 0, &pData, 0))) {
            CopyMemory(pData, m_vertices, totalBytes);
            m_pVB->Unlock();
        }
    }
    return TRUE;
}

BOOL EffectElementA::ReleaseChild()
{
    if (m_child) { m_child->Release(); m_child = NULL; }
    return TRUE;
}

BOOL EffectElementA::DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                    float uvOffU, float uvOffV,
                                    IDirect3DTexture9* overrideTex)
{
    (void)t;
    if (!g_pD3DDevice || !m_vertices) return FALSE;
    int count = m_vertexCount;
    if (count <= 0) return TRUE;

    if (world) g_pD3DDevice->SetTransform(D3DTS_WORLD, world);

    g_pD3DDevice->SetFVF(D3DFVF_TEXVERTEX);
    D3DTEXVERTEX* temp = new D3DTEXVERTEX[count + 0x32];
    CopyMemory(temp, m_vertices, count * sizeof(D3DTEXVERTEX));

    // Per-particle color / UV (design §5.8). MulColor255 with 0xFFFFFFFF is
    // the identity, so the legacy Draw() path is unchanged.
    for (int i = 0; i < count; i++) {
        temp[i].color = MulColor255(temp[i].color, colorMul);
        temp[i].tu += uvOffU;
        temp[i].tv += uvOffV;
    }

    int v = 0;
    int drawnGroups = 0;
    if (m_numTex > 0) {
        for (int i = 0; i < m_numTex && i < 8; i++) {
            g_pD3DDevice->SetTexture(0, overrideTex ? overrideTex : m_textures[i]);
            int cnt = m_counts[i];
            g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, cnt, temp + v * 3, 0x24);
            v += 1 + cnt;
            drawnGroups++;
        }
    }
    if (m_numGroups != 0) {
        g_pD3DDevice->SetTexture(0, overrideTex);
    }
    for (int k = 0; k < m_numGroups; k++) {
        int ci = drawnGroups + k;
        if (ci >= 4) break;
        int cnt = m_counts[ci];
        g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, cnt, temp + v * 3, 0x24);
        v += 1 + cnt;
    }
    delete[] temp;
    return TRUE;
}

BOOL EffectElementB::Setup(BYTE* chunk)
{
    m_chunk = chunk;
    m_w28    = *(WORD*)(chunk + 0x10);
    m_numLod = *(WORD*)(chunk + 0x12);
    m_w2c    = *(WORD*)(chunk + 0x14);
    m_w2e    = *(WORD*)(chunk + 0x16);
    m_pTex   = FindCachedTexture(chunk + 0x18);
    return TRUE;
}

BOOL EffectElementB::DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                    float uvOffU, float uvOffV,
                                    IDirect3DTexture9* overrideTex)
{
    if (!g_pD3DDevice || !m_chunk) return FALSE;

    if (world) g_pD3DDevice->SetTransform(D3DTS_WORLD, world);

    g_pD3DDevice->SetTexture(0, overrideTex ? overrideTex : m_pTex);
    g_pD3DDevice->SetFVF(FVF_SIMPLE);

    BYTE* block = m_chunk + 0x28;
    int lodCount = (int)m_numLod;
    int sel = 0;
    if (lodCount > 0) {
        while ((float)sel / (float)lodCount < t) {
            int c = (int)*(short*)(block + 2);
            sel++;
            block += 4 + c * 0x90;
            if (lodCount <= sel) return TRUE;
        }
        int count = (int)*(short*)(block + 2);
        if (count <= 0) return TRUE;
        int numVerts = count * 6;
        BYTE* raw = new BYTE[count * 0x90];
        CopyMemory(raw, block + 4, count * 0x90);
        SimpleVertex* v = (SimpleVertex*)raw;
        for (int i = 0; i < numVerts; i++) {
            v[i].color = MulColor255(v[i].color, colorMul);
            v[i].u += uvOffU;
            v[i].v += uvOffV;
        }
        g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, count * 2, raw, sizeof(SimpleVertex));
        delete[] raw;
    }
    return TRUE;
}

BOOL EffectElementC::Setup(BYTE* chunk)
{
    m_chunk = chunk;
    m_chunkSize = (int)(((*(DWORD*)(chunk + 4) >> 7) & 0x7ffff) * 16);
    m_w28 = *(WORD*)(chunk + 0x10);
    m_w2a = *(WORD*)(chunk + 0x12);
    m_w2c = *(WORD*)(chunk + 0x14);
    m_w2e = *(WORD*)(chunk + 0x16);

    DWORD d18 = *(DWORD*)(chunk + 0x18);
    m_triCount = *(WORD*)(chunk + 0x1a);
    DWORD d1c = *(DWORD*)(chunk + 0x1c);
    short s1e = *(short*)(chunk + 0x1e);

    m_indices = (WORD*)(chunk + 0x10 + (short)d18);
    m_colors  = (DWORD*)(chunk + 0x10 + (short)d1c);
    m_uvs     = (float*)(chunk + 0x10 + s1e);

    m_pTex = FindCachedTexture(chunk + 0x20);

    m_posA = (float*)(chunk + 0x30);
    m_posB = (float*)(chunk + ((int)m_w2c + 3) * 16);
    return TRUE;
}

BOOL EffectElementC::DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                    float uvOffU, float uvOffV,
                                    IDirect3DTexture9* overrideTex)
{
    if (!g_pD3DDevice || !m_chunk) return FALSE;

    if (world) g_pD3DDevice->SetTransform(D3DTS_WORLD, world);

    g_pD3DDevice->SetTexture(0, overrideTex ? overrideTex : m_pTex);
    g_pD3DDevice->SetFVF(FVF_SIMPLE);

    int numVerts = (int)m_triCount * 3;
    if (numVerts <= 0) return TRUE;
    SimpleVertex* buf = new SimpleVertex[numVerts];
    ZeroMemory(buf, sizeof(SimpleVertex) * numVerts);

    // Safety bounds: the original binary assumes the 2008-era type-0x1F
    // layout. Newer FFXI data can contain indices outside the loaded file
    // (the original Palladium .exe also crashes with C0000005 there), so skip
    // such vertices instead of faulting.
    const BYTE* fileStart = m_sourceFile ? m_sourceFile->pdat : NULL;
    DWORD fileSize = m_sourceFile ? m_sourceFile->dwSize : 0;
    const BYTE* fileEnd = fileStart ? fileStart + fileSize : NULL;
#define IN_FILE_RANGE(ptr, size) (fileStart != NULL && \
        (const BYTE*)(ptr) >= fileStart && (const BYTE*)(ptr) + (size) <= fileEnd && \
        (const BYTE*)(ptr) + (size) >= (const BYTE*)(ptr))
    for (int i = 0; i < numVerts; i++) {
        if (!IN_FILE_RANGE(m_indices + i, 2)) continue;
        int idx = (int)m_indices[i];
        const float* a = m_posA + idx * 3;
        const float* b = m_posB + idx * 3;
        if (!IN_FILE_RANGE(a, 12) || !IN_FILE_RANGE(b, 12)) continue;
        if (!IN_FILE_RANGE(m_colors + i, 4) || !IN_FILE_RANGE(m_uvs + i * 2, 8)) continue;
        buf[i].x = a[0] + (b[0] - a[0]) * t;
        buf[i].y = a[1] + (b[1] - a[1]) * t;
        buf[i].z = a[2] + (b[2] - a[2]) * t;
        buf[i].u = m_uvs[i * 2 + 0] + uvOffU;
        buf[i].v = m_uvs[i * 2 + 1] + uvOffV;
        buf[i].color = MulColor255(m_colors[i], colorMul);
    }
#undef IN_FILE_RANGE
    g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (int)m_triCount, buf, sizeof(SimpleVertex));
    delete[] buf;
    return TRUE;
}
