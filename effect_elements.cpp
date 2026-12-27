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

void TransformElementPosition(const D3DMATRIX* matrix,
                              float x, float y, float z, float out[3])
{
    if (!out) return;
    if (!matrix) {
        out[0] = x; out[1] = y; out[2] = z;
        return;
    }
    D3DXVECTOR3 src(x, y, z), dst;
    D3DXVec3TransformCoord(&dst, &src, (const D3DXMATRIX*)matrix);
    out[0] = dst.x; out[1] = dst.y; out[2] = dst.z;
}

void BuildElementANormalMatrix(const D3DMATRIX* particleMatrix,
                               const D3DMATRIX* viewMatrix,
                               const float texParam[3],
                               D3DXMATRIX* outMatrix)
{
    if (!outMatrix) return;
    D3DXMATRIX p, v, r, m;
    if (particleMatrix) memcpy(&p, particleMatrix, sizeof(p));
    else D3DXMatrixIdentity(&p);
    if (viewMatrix) memcpy(&v, viewMatrix, sizeof(v));
    else D3DXMatrixIdentity(&v);
    float yaw = texParam ? texParam[1] : 0.0f;
    float pitch = texParam ? texParam[0] : 0.0f;
    float roll = texParam ? texParam[2] : 0.0f;
    D3DXMatrixRotationYawPitchRoll(&r, yaw, pitch, roll);
    D3DXMatrixMultiply(&m, &p, &v);
    D3DXMatrixMultiply(outMatrix, &m, &r);
}

void NormalizeElementCWeights(const float* weights, int count, float out[4])
{
    if (!out) return;
    out[0] = out[1] = out[2] = out[3] = 0.0f;
    if (!weights || count <= 0 || count > 4) return;
    float sum = 0.0f;
    for (int i = 0; i < count; i++) sum += weights[i];
    if (sum <= 0.0f) return;
    for (int i = 0; i < count; i++) out[i] = weights[i] / sum;
}

void BlendElementCPosition(const float* const base[4], int count,
                           const float normWeights[4], int vertexIndex,
                           float out[3])
{
    if (!out) return;
    out[0] = out[1] = out[2] = 0.0f;
    if (!base || !normWeights || count <= 0 || count > 4 || vertexIndex < 0) return;
    for (int k = 0; k < count; k++) {
        if (!base[k]) continue;
        const float* p = base[k] + vertexIndex * 3;
        out[0] += p[0] * normWeights[k];
        out[1] += p[1] * normWeights[k];
        out[2] += p[2] * normWeights[k];
    }
}

BOOL EffectElementA::Setup(BYTE* chunk)
{
    ChunkView view = GetChunkView(chunk, m_sourceFile);
    if (!view.IsValid() || view.size < 0x18) return FALSE;

    DWORD field28 = 0;
    signed char numTex = 0, numGroups = 0;
    short vc = 0;
    if (!ChunkRead(view, 0x10, &field28) ||
        !ChunkRead(view, 0x14, &numTex) ||
        !ChunkRead(view, 0x15, &numGroups) ||
        !ChunkRead(view, 0x16, &vc)) return FALSE;
    if (vc < 0 || numTex < 0 || numGroups < 0) return FALSE;

    const int total = (int)numTex + (int)numGroups;
    if (total <= 0 || total > 0x1000) return FALSE;

    m_field28 = field28;
    m_numTex = (int)numTex;
    m_numGroups = (int)numGroups;
    m_vertexCount = (int)vc * 3;

    // AltanaView FUN_0040b9d0: chunk+0x16 is the total triangle count;
    // the per-texture/group triangle counts start at chunk+0x18 (total shorts).
    m_counts.resize((size_t)total);
    int sum = 0;
    for (int i = 0; i < total; i++) {
        short c = 0;
        if (!ChunkRead(view, (size_t)(0x18 + i * 2), &c) || c < 0) return FALSE;
        sum += c;
        m_counts[(size_t)i] = (int)c;
    }
    if (m_vertexCount != sum * 3) {
        LogAppend("%4.4s: data missmatch. l=%d tnum=%d colnum=%d numVer=%d \r\n",
                  (char*)chunk, m_field28, m_numTex, m_numGroups, m_vertexCount);
    }

    const int texCount = m_numTex;
    size_t local_c = 0x18 + (size_t)total * 2;
    if (texCount > 0) {
        // AltanaView scans forward 2 bytes at a time until a printable pair
        // is found (the counts array is followed by zero padding).
        size_t scan = local_c;
        bool found = false;
        while (scan + 2 <= view.size) {
            BYTE b0 = view.data[scan];
            BYTE b1 = view.data[scan + 1];
            if (b0 >= 0x20 && b0 <= 0x7e && b1 >= 0x20 && b1 <= 0x7e) {
                found = true;
                break;
            }
            scan += 2;
        }
        if (!found) return FALSE;
        local_c = scan;
    } else {
        // AltanaView FUN_0040b9d0 when numTex == 0: pad counts to 4-byte units.
        int pad = (-1 - total) & 3;
        local_c += (size_t)pad * 2;
    }
    if (!ChunkInRange(view, local_c, (size_t)texCount * 0x10u)) return FALSE;
    m_textures.resize((size_t)texCount);
    for (int i = 0; i < texCount; i++) {
        m_textures[(size_t)i] = ResolveElementTexture(m_sourceFile, chunk + local_c);
        local_c += 0x10;
    }

    size_t totalBytes = (size_t)m_vertexCount * sizeof(D3DTEXVERTEX);
    if (!ChunkInRange(view, local_c, totalBytes)) {
        m_vertices = NULL;
        return FALSE;
    }
    m_vertices = (D3DTEXVERTEX*)(chunk + local_c);
    return TRUE;
}

BOOL EffectElementA::ReleaseChild()
{
    if (m_child) { m_child->Release(); m_child = NULL; }
    return TRUE;
}

BOOL EffectElementA::DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                    float uvOffU, float uvOffV,
                                    GfxTexture* overrideTex,
                                    const float* texColor, const float* texParam,
                                    const float* particleWeights)
{
    (void)t; (void)particleWeights;
    if (!GfxIsReady() || !m_vertices) return FALSE;
    int count = m_vertexCount;
    if (count <= 0) return TRUE;

    const bool overridePass = (overrideTex != NULL && texColor != NULL);
    DWORD overrideColor = 0;
    if (overridePass) {
        float particleAlpha = (float)((colorMul >> 24) & 0xff) / 255.0f;
        overrideColor = PackOverrideColorRGBA(texColor, particleAlpha);
    }

    D3DXMATRIX wmat, viewMat, normalMat;
    if (world) memcpy(&wmat, world, sizeof(wmat));
    else D3DXMatrixIdentity(&wmat);
    if (overridePass) {
        GetEffectViewMatrix(&viewMat);
        BuildElementANormalMatrix(world ? &wmat : NULL, &viewMat, texParam,
                                  &normalMat);
    }

    m_scratch.resize((size_t)count + 0x32);
    D3DTEXVERTEX* temp = m_scratch.data();
    CopyMemory(temp, m_vertices, count * sizeof(D3DTEXVERTEX));

    for (int i = 0; i < count; i++) {
        float p[3];
        TransformElementPosition(world ? &wmat : NULL,
                                 m_vertices[i].x, m_vertices[i].y,
                                 m_vertices[i].z, p);
        temp[i].x = p[0]; temp[i].y = p[1]; temp[i].z = p[2];
        if (overridePass) {
            temp[i].color = ApplyOverrideColor(temp[i].color, overrideColor);
            D3DXVECTOR3 n(m_vertices[i].hx, m_vertices[i].hy, m_vertices[i].hz);
            D3DXVec3TransformNormal(&n, &n, &normalMat);
            if (D3DXVec3Length(&n) > 1e-6f) D3DXVec3Normalize(&n, &n);
            OverrideUvFromNormal(n.x, n.y, n.z, &temp[i].tu, &temp[i].tv);
            temp[i].hx = temp[i].hy = temp[i].hz = 0.0f;
        } else {
            temp[i].hx = temp[i].hy = temp[i].hz = 0.0f;
            temp[i].color = MulColor255(temp[i].color, colorMul);
            temp[i].tu += uvOffU;
            temp[i].tv += uvOffV;
        }
    }

    int v = 0;
    int drawnGroups = 0;
    if (m_numTex > 0) {
        int texEntries = (int)m_textures.size();
        if (texEntries > (int)m_counts.size()) texEntries = (int)m_counts.size();
        for (int i = 0; i < texEntries; i++) {
            int cnt = m_counts[(size_t)i];
            GfxDrawPrimitives(GFX_LAYOUT_TEXVERTEX,
                              overrideTex ? overrideTex : m_textures[(size_t)i],
                              temp + v * 3, (UINT)(cnt * 3), 36,
                              D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            v += cnt;
            drawnGroups++;
        }
    }
    for (int k = 0; k < m_numGroups; k++) {
        int ci = drawnGroups + k;
        if (ci >= (int)m_counts.size()) break;
        int cnt = m_counts[(size_t)ci];
        GfxDrawPrimitives(GFX_LAYOUT_TEXVERTEX, overrideTex,
                          temp + v * 3, (UINT)(cnt * 3), 36,
                          D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        v += cnt;
    }
    return TRUE;
}

BOOL EffectElementB::Setup(BYTE* chunk)
{
    if (!chunk) return FALSE;
    ChunkView view = GetChunkView(chunk, m_sourceFile);
    if (!view.IsValid() || view.size < 0x28) return FALSE;

    WORD w28 = 0, numLod = 0, w2c = 0, w2e = 0;
    if (!ChunkRead(view, 0x10, &w28) || !ChunkRead(view, 0x12, &numLod) ||
        !ChunkRead(view, 0x14, &w2c) || !ChunkRead(view, 0x16, &w2e))
        return FALSE;

    size_t off = 0x28;
    for (int i = 0; i < (int)numLod; i++) {
        short c = 0;
        if (!ChunkRead(view, off + 2, &c)) return FALSE;
        if (c < 0) break;
        size_t blockBytes = 4u + (size_t)c * 0x90u;
        if (!ChunkInRange(view, off, blockBytes)) return FALSE;
        off += blockBytes;
    }

    m_chunk = chunk;
    m_chunkSize = (int)view.size;
    m_w28 = w28;
    m_numLod = numLod;
    m_w2c = w2c;
    m_w2e = w2e;
    m_pTex = ResolveElementTexture(m_sourceFile, chunk + 0x18);
    return TRUE;
}

BOOL EffectElementB::DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                    float uvOffU, float uvOffV,
                                    GfxTexture* overrideTex,
                                    const float* texColor, const float* texParam,
                                    const float* particleWeights)
{
    (void)particleWeights;
    (void)texColor; (void)texParam;
    if (overrideTex != NULL) return TRUE; // B has no second pass
    if (!GfxIsReady() || !m_chunk || m_chunkSize < 0x28) return FALSE;

    D3DXMATRIX wmat;
    if (world) memcpy(&wmat, world, sizeof(wmat));
    else D3DXMatrixIdentity(&wmat);

    BYTE* block = m_chunk + 0x28;
    const BYTE* chunkEnd = m_chunk + m_chunkSize;
    int lodCount = (int)m_numLod;
    int sel = 0;
    if (lodCount > 0) {
        sel = (int)((float)lodCount * t);
        if (sel < 0) sel = 0;
        if (sel >= lodCount) sel = lodCount - 1;
        for (int i = 0; i < sel; i++) {
            if (block + 4 > chunkEnd) return TRUE;
            int c = (int)*(short*)(block + 2);
            if (c < 0) return TRUE;
            size_t step = 4u + (size_t)c * 0x90u;
            if (step > (size_t)(chunkEnd - block)) return TRUE;
            block += step;
        }
        if (block + 4 > chunkEnd) return TRUE;
        int count = (int)*(short*)(block + 2);
        if (count <= 0) return TRUE;
        size_t rawBytes = (size_t)count * 0x90u;
        if (rawBytes > (size_t)(chunkEnd - (block + 4))) return TRUE;
        int numVerts = count * 6;
        m_scratch.resize((size_t)numVerts);
        SimpleVertex* v = m_scratch.data();
        CopyMemory(v, block + 4, rawBytes);
        for (int i = 0; i < numVerts; i++) {
            float p[3];
            TransformElementPosition(&wmat, v[i].x, v[i].y, v[i].z, p);
            v[i].x = p[0]; v[i].y = p[1]; v[i].z = p[2];
            v[i].color = MulColor255(v[i].color, colorMul);
            v[i].u += uvOffU;
            v[i].v += uvOffV;
        }
        GfxDrawPrimitives(GFX_LAYOUT_SIMPLE, m_pTex, v, (UINT)(count * 6), 24,
                          D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
    return TRUE;
}

BOOL EffectElementC::Setup(BYTE* chunk)
{
    if (!chunk) return FALSE;
    ChunkView view = GetChunkView(chunk, m_sourceFile);
    if (!view.IsValid() || view.size < 0x30) return FALSE;

    WORD w28 = 0, w2c = 0, w2e = 0, triCount = 0;
    if (!ChunkRead(view, 0x10, &w28) || !ChunkRead(view, 0x14, &w2c) ||
        !ChunkRead(view, 0x16, &w2e) || !ChunkRead(view, 0x1a, &triCount))
        return FALSE;
    int weightCount = (int)chunk[0x12];
    if (weightCount < 1 || weightCount > 4) return FALSE;
    if (w2c != w2e) return FALSE;

    size_t stride = ((size_t)w2e + 3u * (size_t)w2c) * 4u;
    size_t needed = 0x30u;
    if (stride > (SIZE_MAX - needed) / (size_t)weightCount) return FALSE;
    needed += (size_t)weightCount * stride;
    size_t colorsBytes = (size_t)triCount * 3u * 4u;
    size_t uvsBytes = (size_t)triCount * 6u * 4u;
    size_t indicesBytes = (size_t)triCount * 3u * 2u;
    if (colorsBytes > SIZE_MAX - needed) return FALSE;
    needed += colorsBytes;
    if (uvsBytes > SIZE_MAX - needed) return FALSE;
    needed += uvsBytes;
    if (indicesBytes > SIZE_MAX - needed) return FALSE;
    needed += indicesBytes;
    if (needed > view.size) return FALSE;

    m_chunk = chunk;
    m_chunkSize = (int)view.size;
    m_w28 = w28;
    m_weightCount = weightCount;
    m_w2c = w2c;
    m_w2e = w2e;
    m_triCount = triCount;
    m_pTex = ResolveElementTexture(m_sourceFile, chunk + 0x20);

    const BYTE* p = chunk + 0x30;
    for (int k = 0; k < 4; k++) m_posBase[k] = NULL;
    for (int k = 0; k < m_weightCount; k++)
        m_posBase[k] = (const float*)(p + (size_t)k * stride);
    p += (size_t)m_weightCount * stride;
    m_colors = (DWORD*)p;
    p += colorsBytes;
    m_uvs = (float*)p;
    p += uvsBytes;
    m_indices = (WORD*)p;
    return TRUE;
}

BOOL EffectElementC::DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                    float uvOffU, float uvOffV,
                                    GfxTexture* overrideTex,
                                    const float* texColor, const float* texParam,
                                    const float* particleWeights)
{
    (void)t; (void)texColor; (void)texParam;
    if (overrideTex != NULL) return TRUE; // C has no second pass
    if (!GfxIsReady() || !m_chunk) return FALSE;
    if (m_weightCount < 1 || m_weightCount > 4 || m_triCount == 0) return TRUE;

    float normW[4];
    if (particleWeights) NormalizeElementCWeights(particleWeights, m_weightCount, normW);
    else { normW[0] = 1.0f; normW[1] = normW[2] = normW[3] = 0.0f; }
    float sum = 0.0f;
    for (int k = 0; k < m_weightCount; k++) sum += normW[k];
    if (sum <= 0.0f) return TRUE;

    D3DXMATRIX wmat;
    if (world) memcpy(&wmat, world, sizeof(wmat));
    else D3DXMatrixIdentity(&wmat);

    const float* bases[4] = { m_posBase[0], m_posBase[1], m_posBase[2], m_posBase[3] };
    int numVerts = (int)m_triCount * 3;
    m_scratch.resize((size_t)numVerts);
    SimpleVertex* buf = m_scratch.data();
    ZeroMemory(buf, sizeof(SimpleVertex) * numVerts);

    for (int i = 0; i < numVerts; i++) {
        int idx = (int)m_indices[i];
        if (idx < 0 || idx >= (int)m_w2c) continue;
        float bp[3];
        BlendElementCPosition(bases, m_weightCount, normW, idx, bp);
        float wp[3];
        TransformElementPosition(&wmat, bp[0], bp[1], bp[2], wp);
        buf[i].x = wp[0]; buf[i].y = wp[1]; buf[i].z = wp[2];
        buf[i].u = m_uvs[i * 2 + 0] + uvOffU;
        buf[i].v = m_uvs[i * 2 + 1] + uvOffV;
        buf[i].color = MulColor255(m_colors[i], colorMul);
    }

    GfxDrawPrimitives(GFX_LAYOUT_SIMPLE, m_pTex, buf, (UINT)(m_triCount * 3), 24,
                      D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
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
                                        GfxTexture* overrideTex,
                                        const float* texColor, const float* texParam,
                                        const float* particleWeights)
{
    (void)t; (void)uvOffU; (void)uvOffV; (void)texColor; (void)texParam;
    (void)particleWeights;
    // AltanaView ring vtable+0xc (second/override pass) is FUN_0040b540, an
    // empty function: nothing is drawn on the type-0x55 override pass.
    if (overrideTex != NULL) return TRUE;
    if (!GfxIsReady()) return FALSE;
    if (m_sides <= 0) return TRUE; // malformed 0x3A payload: draw nothing

    // FUN_0040d160 reads the particle colour floats directly and doubles the
    // alpha channel before converting to bytes. Palladium passes the
    // quantised ARGB (PackColorRGBA); doubling the byte differs from
    // clamp(2*A)*255+0.5 by at most one unit.
    DWORD a = (colorMul >> 24) & 0xffu;
    a = (a > 127u) ? 0xffu : a * 2u;
    DWORD particleColor = (a << 24) | (colorMul & 0x00ffffffu);

    int count = m_sides * 4 + 6;
    m_scratch.resize((size_t)count);
    RingVertex* verts = m_scratch.data();
    int n = BuildRingVertices(m_sides, m_radius, m_ringColor, world, particleColor, verts, count);
    if (n >= 3) {
        // Vertices are already transformed by the particle matrix; AltanaView
        // FUN_0040d160 uses FVF 0x42 (XYZ|DIFFUSE), no texture, and one
        // triangle strip with primitiveCount = vertexCount - 2.
        GfxDrawPrimitives(GFX_LAYOUT_COLOR, NULL, verts, (UINT)n, 16,
                          D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    }
    return TRUE;
}
