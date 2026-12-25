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
                                    IDirect3DTexture9* overrideTex,
                                    const float* texColor, const float* texParam)
{
    (void)t;
    if (!g_pD3DDevice || !m_vertices) return FALSE;
    int count = m_vertexCount;
    if (count <= 0) return TRUE;

    // Second pass (AltanaView FUN_0040bf00):
    //   color = TEXCOLOR RGB, alpha = 2 * TEXCOLOR.a * particle alpha;
    //   matrix = world * RotationYawPitchRoll(yaw=tp[1], pitch=tp[0], roll=tp[2]);
    //   UV = normal-derived (2*nx*nz+0.5, 2*ny*nz+0.5) from the transformed normal.
    const bool overridePass = (overrideTex != NULL && texColor != NULL);
    DWORD overrideColor = 0;
    if (overridePass) {
        float particleAlpha = (float)((colorMul >> 24) & 0xff) / 255.0f;
        overrideColor = PackOverrideColorRGBA(texColor, particleAlpha);
    }

    D3DXMATRIX passMat;
    const D3DXMATRIX* pPassMat = NULL;
    if (overridePass && texParam != NULL) {
        // AltanaView also multiplies a runtime global matrix (0x45d614) here;
        // Palladium has no equivalent, so it is treated as identity.
        D3DXMATRIX rot;
        D3DXMatrixRotationYawPitchRoll(&rot, texParam[1], texParam[0], texParam[2]);
        if (world) {
            D3DXMATRIX wmat;
            memcpy(&wmat, world, sizeof(D3DMATRIX));
            D3DXMatrixMultiply(&passMat, &wmat, &rot);
        } else {
            passMat = rot;
        }
        pPassMat = &passMat;
        g_pD3DDevice->SetTransform(D3DTS_WORLD, pPassMat);
    } else if (world) {
        g_pD3DDevice->SetTransform(D3DTS_WORLD, world);
    }

    g_pD3DDevice->SetFVF(D3DFVF_TEXVERTEX);
    D3DTEXVERTEX* temp = new D3DTEXVERTEX[count + 0x32];
    CopyMemory(temp, m_vertices, count * sizeof(D3DTEXVERTEX));

    // Per-particle color / UV (design §5.8). MulColor255 with 0xFFFFFFFF is
    // the identity, so the legacy Draw() path is unchanged.
    for (int i = 0; i < count; i++) {
        if (overridePass) {
            temp[i].color = ApplyOverrideColor(temp[i].color, overrideColor);
            if (pPassMat) {
                // Row-vector normal transform: n' = n * upper3x3(passMat).
                float nx = temp[i].hx * pPassMat->_11 + temp[i].hy * pPassMat->_21 + temp[i].hz * pPassMat->_31;
                float ny = temp[i].hx * pPassMat->_12 + temp[i].hy * pPassMat->_22 + temp[i].hz * pPassMat->_32;
                float nz = temp[i].hx * pPassMat->_13 + temp[i].hy * pPassMat->_23 + temp[i].hz * pPassMat->_33;
                OverrideUvFromNormal(nx, ny, nz, &temp[i].tu, &temp[i].tv);
            } else {
                temp[i].tu += uvOffU;
                temp[i].tv += uvOffV;
            }
        } else {
            temp[i].color = MulColor255(temp[i].color, colorMul);
            temp[i].tu += uvOffU;
            temp[i].tv += uvOffV;
        }
    }

    int v = 0;
    int drawnGroups = 0;
    if (m_numTex > 0) {
        for (int i = 0; i < m_numTex && i < 8; i++) {
            g_pD3DDevice->SetTexture(0, overrideTex ? overrideTex : m_textures[i]);
            int cnt = m_counts[i];
            g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLELIST, cnt, temp + v * 3, 0x24);
            // AltanaView advances by count*3 vertices (v is in triangles here).
            v += cnt;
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
        v += cnt;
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
                                    IDirect3DTexture9* overrideTex,
                                    const float* texColor, const float* texParam)
{
    // AltanaView's vtable+0xc (second-pass) routines for the ElementB/ElementC
    // types are not reverse-engineered; the 0x40bf00 TEXCOLOR/TEXPARAM formula
    // is only verified for ElementA (type 0x1F). For B/C the override pass
    // therefore only binds overrideTex and keeps the pass-1 colour multiply
    // and UV offsets unchanged; revisit if the B/C second-pass code is analyzed.
    (void)texColor;
    (void)texParam;
    if (!g_pD3DDevice || !m_chunk) return FALSE;

    if (world) g_pD3DDevice->SetTransform(D3DTS_WORLD, world);

    g_pD3DDevice->SetTexture(0, overrideTex ? overrideTex : m_pTex);
    g_pD3DDevice->SetFVF(FVF_SIMPLE);

    BYTE* block = m_chunk + 0x28;
    int lodCount = (int)m_numLod;
    int sel = 0;
    if (lodCount > 0) {
        // AltanaView FUN_0040c4e0: lod = (int)(lodCount * particleRatio).
        sel = (int)((float)lodCount * t);
        if (sel < 0) sel = 0;
        if (sel >= lodCount) sel = lodCount - 1;
        for (int i = 0; i < sel; i++) {
            int c = (int)*(short*)(block + 2);
            if (c < 0) return TRUE;
            block += 4 + c * 0x90;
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
                                    IDirect3DTexture9* overrideTex,
                                    const float* texColor, const float* texParam)
{
    // AltanaView's vtable+0xc (second-pass) routines for the ElementB/ElementC
    // types are not reverse-engineered; the 0x40bf00 TEXCOLOR/TEXPARAM formula
    // is only verified for ElementA (type 0x1F). For B/C the override pass
    // therefore only binds overrideTex and keeps the pass-1 colour multiply
    // and UV offsets unchanged; revisit if the B/C second-pass code is analyzed.
    (void)texColor;
    (void)texParam;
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

// =============================================================================
// Ring element (kind 0x24, id 'ring')
// REA of AltanaView:
//   FUN_0040d790 creates the 0x24-byte object (vtable 0x451e5c) with +8 = 8.
//   vtable+4  = FUN_0040d0f0 (ElementCommand, list2 0x3A)
//   vtable+8  = FUN_0040d160 (draw)
//   vtable+0xc= FUN_0040b540 (empty: no override pass)
// =============================================================================

// AltanaView FUN_00401f70: per-channel min(255, (a*b) >> 7).
static DWORD MulColor128Channel(DWORD a, DWORD b)
{
    DWORD p = a * b; // 0..65025
    return (p >= 0x8000u) ? 0xffu : (p >> 7);
}

DWORD MulColor128(DWORD color, DWORD mul)
{
    return (MulColor128Channel((color >> 24) & 0xff, (mul >> 24) & 0xff) << 24) |
           (MulColor128Channel((color >> 16) & 0xff, (mul >> 16) & 0xff) << 16) |
           (MulColor128Channel((color >> 8)  & 0xff, (mul >> 8)  & 0xff) << 8)  |
            MulColor128Channel(color & 0xff, mul & 0xff);
}

// The 0x3A record stores its colours with bytes 0 and 2 swapped relative to
// D3DCOLOR ARGB; FUN_0040d0f0 swaps them in place after copying.
static DWORD RingSwapRB(DWORD c)
{
    return ((c >> 16) & 0xffu) | ((c & 0xffu) << 16) | (c & 0xff00u) | (c & 0xff000000u);
}

int BuildRingVertices(int sides, const float radius[3], const DWORD ringColor[3],
                      const D3DMATRIX* world, DWORD particleColor,
                      RingVertex* out, int maxOut)
{
    if (!radius || !ringColor || !out || sides <= 0) return 0;
    int total = sides * 4 + 6;
    if (total > maxOut) return 0;

    DWORD colors[3];
    colors[0] = MulColor128(particleColor, ringColor[0]);
    colors[1] = MulColor128(particleColor, ringColor[1]);
    colors[2] = MulColor128(particleColor, ringColor[2]);

    D3DXMATRIX ident;
    if (!world) {
        D3DXMatrixIdentity(&ident);
        world = &ident;
    }
    const D3DXMATRIX* mat = (const D3DXMATRIX*)world;

    const float twoPi = 6.28318530717958647692f;
    for (int i = 0; i <= sides; i++) {
        float ang = ((float)i * twoPi) / (float)sides;
        float c = cosf(ang);
        float s = sinf(ang);
        D3DXVECTOR3 src, dst;

        RingVertex* p1 = &out[1 + 2 * i];               // inner  (R0)
        RingVertex* p2 = &out[2 + 2 * i];               // middle (R1)
        RingVertex* p3 = &out[2 * sides + 3 + 2 * i];   // middle (R1, copy)
        RingVertex* p4 = &out[2 * sides + 4 + 2 * i];   // outer  (R2)

        src = D3DXVECTOR3(c * radius[0], s * radius[0], 0.0f);
        D3DXVec3TransformCoord(&dst, &src, mat);
        p1->x = dst.x; p1->y = dst.y; p1->z = dst.z; p1->color = colors[0];

        src = D3DXVECTOR3(c * radius[1], s * radius[1], 0.0f);
        D3DXVec3TransformCoord(&dst, &src, mat);
        p2->x = dst.x; p2->y = dst.y; p2->z = dst.z; p2->color = colors[1];
        p3->x = dst.x; p3->y = dst.y; p3->z = dst.z; p3->color = colors[1];

        src = D3DXVECTOR3(c * radius[2], s * radius[2], 0.0f);
        D3DXVec3TransformCoord(&dst, &src, mat);
        p4->x = dst.x; p4->y = dst.y; p4->z = dst.z; p4->color = colors[2];
    }
    // AltanaView duplicates the first R0 vertex at index 0 and the last R2
    // vertex at the end so the single triangle strip starts and closes cleanly.
    out[0] = out[1];
    out[total - 1] = out[total - 2];
    return total;
}

EffectElementRing::EffectElementRing() : m_sides(8)
{
    m_radius[0] = m_radius[1] = m_radius[2] = 0.0f;
    m_ringColor[0] = m_ringColor[1] = m_ringColor[2] = 0;
}

BOOL EffectElementRing::Setup(BYTE* chunk)
{
    // The ring has no element chunk in the DAT; AltanaView constructs it with
    // sides = 8 and fills the rest from list2 0x3A (FUN_0040d0f0).
    (void)chunk;
    m_sides = 8;
    m_radius[0] = m_radius[1] = m_radius[2] = 0.0f;
    m_ringColor[0] = m_ringColor[1] = m_ringColor[2] = 0;
    return TRUE;
}

BOOL EffectElementRing::ElementCommand(DWORD arg)
{
    // AltanaView FUN_0040d0f0 (ring vtable+4). arg is the address of the
    // list2 0x3A record's rec+4 payload (0x40d790 pushes ESI = rec+4):
    //   +0x00..+0x08 : radius[0..2]  (rec+0x04..0x0C)
    //   +0x10..+0x18 : colours 0..2  (rec+0x14..0x1C; rec+0x10 is skipped)
    //   +0x20        : side count    (rec+0x24 byte)
    const BYTE* p = (const BYTE*)(UINT_PTR)arg;
    if (!p) return FALSE;
    m_radius[0] = *(const float*)(p + 0x00);
    m_radius[1] = *(const float*)(p + 0x04);
    m_radius[2] = *(const float*)(p + 0x08);
    m_ringColor[0] = RingSwapRB(*(const DWORD*)(p + 0x10));
    m_ringColor[1] = RingSwapRB(*(const DWORD*)(p + 0x14));
    m_ringColor[2] = RingSwapRB(*(const DWORD*)(p + 0x18));
    m_sides = (int)p[0x20];
    return TRUE;
}

BOOL EffectElementRing::DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                        float uvOffU, float uvOffV,
                                        IDirect3DTexture9* overrideTex,
                                        const float* texColor, const float* texParam)
{
    (void)t; (void)uvOffU; (void)uvOffV; (void)texColor; (void)texParam;
    // AltanaView ring vtable+0xc (second/override pass) is FUN_0040b540, an
    // empty function: nothing is drawn on the type-0x55 override pass.
    if (overrideTex != NULL) return TRUE;
    if (!g_pD3DDevice) return FALSE;
    if (m_sides <= 0) return TRUE; // malformed 0x3A payload: draw nothing

    // FUN_0040d160 reads the particle colour floats directly and doubles the
    // alpha channel before converting to bytes. Palladium passes the
    // quantised ARGB (PackColorRGBA); doubling the byte differs from
    // clamp(2*A)*255+0.5 by at most one unit.
    DWORD a = (colorMul >> 24) & 0xffu;
    a = (a > 127u) ? 0xffu : a * 2u;
    DWORD particleColor = (a << 24) | (colorMul & 0x00ffffffu);

    int count = m_sides * 4 + 6;
    RingVertex* verts = new RingVertex[count];
    int n = BuildRingVertices(m_sides, m_radius, m_ringColor, world, particleColor, verts, count);
    if (n >= 3) {
        // Vertices are already transformed by the particle matrix; AltanaView
        // FUN_0040d160 uses FVF 0x42 (XYZ|DIFFUSE), no texture, and one
        // triangle strip with primitiveCount = vertexCount - 2.
        D3DXMATRIX ident;
        D3DXMatrixIdentity(&ident);
        g_pD3DDevice->SetTransform(D3DTS_WORLD, &ident);
        g_pD3DDevice->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        g_pD3DDevice->SetTexture(0, NULL);
        g_pD3DDevice->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, n - 2, verts, sizeof(RingVertex));
    }
    delete[] verts;
    return TRUE;
}
