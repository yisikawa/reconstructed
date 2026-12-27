#pragma once

#include "palladium.h"

class EffectElement
{
public:
    EffectElement() : m_color(0x80808080u), m_uvU(0.0f), m_uvV(0.0f), m_child(NULL), m_sourceFile(NULL) {}
    virtual ~EffectElement() {}
    virtual BOOL Setup(BYTE* chunk) = 0;
    // Draw with per-particle parameters (design §5.8):
    //   world      : particle world matrix (NULL keeps the current transform)
    //   t          : particle lifetime ratio 0..1 (ElementB LOD / ElementC lerp)
    //   colorMul   : ARGB multiplier applied to every vertex color (MulColor255)
    //   uvOffU/V   : UV offset added to every vertex
    //   overrideTex: when non-NULL, bound instead of the element's own textures
    //   texColor   : override-pass P_DW_TEXCOLOR (4 floats RGBA); NULL on pass 1.
    //                When non-NULL with overrideTex, the pass color is built from
    //                it (AltanaView FUN_0040bf00) instead of colorMul.
    //   texParam   : override-pass P_DW_TEXPARAM (3 floats yaw/pitch/roll); NULL
    //                on pass 1. Drives the pass-2 rotation / normal-derived UV.
    //   bindOwnTexture: false when groupFlags & 0x100000 (AltanaView passes
    //                !bVar5 to the element draw); the element then leaves the
    //                group's fallback texture (g_pDefaultTexture) bound.
    virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                float uvOffU, float uvOffV,
                                IDirect3DTexture9* overrideTex,
                                const float* texColor, const float* texParam,
                                const float* particleWeights = NULL,
                                bool bindOwnTexture = true) = 0;
    // Legacy entry point: draws with the element's own color / UV / textures.
    virtual BOOL Draw(float t)
    {
        return DrawWithParams(NULL, t, m_color, m_uvU, m_uvV, NULL, NULL, NULL, NULL);
    }
    virtual BOOL ReleaseChild() { return TRUE; }
    // list2 0x3A element command (AltanaView FUN_0040d790: element vtable+4).
    // AltanaView passes the address of the record's rec+4 payload as a DWORD.
    // ElementA/B/C override it with FUN_00428130 (empty no-op); only the ring
    // element (FUN_0040d0f0) acts on it.
    virtual BOOL ElementCommand(DWORD arg) { (void)arg; return TRUE; }

    void SwapRedBlue(DWORD c);
    void SetAlpha(float f);
    void SetBlue(float f);
    void SetGreen(float f);
    void SetRed(float f);
    void SetSourceFile(FFXIFile* f) { m_sourceFile = f; }

    DWORD m_color;      // +0x08 (ARGB)
    float m_uvU, m_uvV; // +0x0c, +0x10
    IUnknown* m_child;  // +0x14
    FFXIFile* m_sourceFile; // DAT file the element's chunk was loaded from
};

// ---- class A: textured mesh with indexed vertex groups -----
class EffectElementA : public EffectElement
{
public:
    EffectElementA() : m_field28(0), m_vertexCount(0), m_numTex(0), m_numGroups(0),
                       m_vertices(NULL), m_pVB(NULL)
    {
        m_counts[0] = m_counts[1] = m_counts[2] = m_counts[3] = 0;
        for (int i = 0; i < 8; i++) m_textures[i] = NULL;
    }
    virtual ~EffectElementA()
    {
        if (m_pVB) { m_pVB->Release(); m_pVB = NULL; }
    }
    virtual BOOL Setup(BYTE* chunk);
    virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                float uvOffU, float uvOffV,
                                IDirect3DTexture9* overrideTex,
                                const float* texColor, const float* texParam,
                                const float* particleWeights,
                                bool bindOwnTexture = true);
    virtual BOOL ReleaseChild();

    DWORD m_field28;       // +0x28
    int   m_vertexCount;   // +0x2c
    int   m_numTex;        // +0x30
    int   m_numGroups;     // +0x34
    int   m_counts[4];     // +0x38
    D3DTEXVERTEX* m_vertices; // +0x48
    IDirect3DTexture9* m_textures[8]; // +0x18
    IDirect3DVertexBuffer9* m_pVB;    // +0x14
};

// ---- class B: LOD mesh ------------------------------------
class EffectElementB : public EffectElement
{
public:
    EffectElementB() : m_chunk(NULL), m_w28(0), m_numLod(0), m_w2c(0), m_w2e(0), m_pTex(NULL) {}
    virtual BOOL Setup(BYTE* chunk);
    virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                float uvOffU, float uvOffV,
                                IDirect3DTexture9* overrideTex,
                                const float* texColor, const float* texParam,
                                const float* particleWeights,
                                bool bindOwnTexture = true);

    BYTE* m_chunk;     // +0x4c
    WORD  m_w28;       // +0x28
    WORD  m_numLod;    // +0x2a
    WORD  m_w2c;       // +0x2c
    WORD  m_w2e;       // +0x2e
    IDirect3DTexture9* m_pTex; // +0x18
};

// ---- class C: interpolated triangle list ------------------
class EffectElementC : public EffectElement
{
public:
    EffectElementC() : m_chunk(NULL), m_chunkSize(0), m_w28(0), m_weightCount(0),
                       m_w2c(0), m_w2e(0), m_colors(NULL), m_indices(NULL),
                       m_uvs(NULL), m_triCount(0), m_pTex(NULL)
    {
        for (int i = 0; i < 4; i++) m_posBase[i] = NULL;
    }
    virtual BOOL Setup(BYTE* chunk);
    virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                float uvOffU, float uvOffV,
                                IDirect3DTexture9* overrideTex,
                                const float* texColor, const float* texParam,
                                const float* particleWeights,
                                bool bindOwnTexture = true);
    virtual BOOL ReleaseChild() { return TRUE; }

    BYTE*  m_chunk;
    int    m_chunkSize;
    WORD   m_w28;
    int    m_weightCount; // chunk+0x12 (1..4)
    WORD   m_w2c;         // chunk+0x14
    WORD   m_w2e;         // chunk+0x16
    DWORD* m_colors;
    WORD*  m_indices;
    float* m_uvs;
    WORD   m_triCount;
    const float* m_posBase[4];
    IDirect3DTexture9* m_pTex;
};

// ElementC weighted-position helpers (AltanaView FUN_0040ca50).
void NormalizeElementCWeights(const float* weights, int count, float out[4]);
void BlendElementCPosition(const float* const base[4], int count,
                           const float normWeights[4], int vertexIndex,
                           float out[3]);

// CPU world-space element helpers (design F-11/F-14).
void TransformElementPosition(const D3DMATRIX* matrix,
                              float x, float y, float z, float out[3]);
void BuildElementANormalMatrix(const D3DMATRIX* particleMatrix,
                               const D3DMATRIX* viewMatrix,
                               const float texParam[3],
                               D3DXMATRIX* outMatrix);

// ---- colour multiply used by the ring element (AltanaView FUN_00401f70) ----
// Per channel: min(255, (a * b) >> 7); saturates when the 16-bit product has
// bit 15 set (>= 0x8000). Unlike MulColor255 this rounds down, not (+127)/255.
DWORD MulColor128(DWORD color, DWORD mul);

// One vertex emitted by EffectElementRing (AltanaView FUN_0040d160).
// FVF D3DFVF_XYZ | D3DFVF_DIFFUSE (0x42), 16 bytes.
struct RingVertex
{
    float x, y, z;
    DWORD color;
};

// Build the triangle-strip vertices for one particle of a ring element.
//   sides      : ring+0x08 (segments around the circle, sides+1 angles)
//   radius     : ring+0x0c/+0x10/+0x14 (inner / middle / outer radius)
//   ringColor  : ring+0x18/+0x1c/+0x20 (ARGB after the 0x3A R/B swap)
//   world      : particle matrix (D3DXVec3TransformCoord; NULL = identity)
//   particleColor: ARGB particle colour with alpha already doubled/clamped
//                  (AltanaView doubles particle alpha before this point)
//   out/maxOut : destination buffer
// Vertex layout (AltanaView FUN_0040d160), total = 4*sides + 6:
//   [0]               = copy of [1]
//   [1+2i]   (R0), [2+2i]   (R1)  for i = 0..sides
//   [2s+3+2i](R1), [2s+4+2i](R2)  for i = 0..sides
//   [4s+5]            = copy of [4s+4]
// Returns the number of vertices written, or 0 when sides <= 0 / buffer small.
int BuildRingVertices(int sides, const float radius[3], const DWORD ringColor[3],
                      const D3DMATRIX* world, DWORD particleColor,
                      RingVertex* out, int maxOut);

// ---- kind 0x24 'ring': concentric annulus around each particle --------
// AltanaView FUN_0040d790 creates a dedicated 0x24-byte object with vtable
// 0x451e5c for kind 0x24 + id 'ring':
//   vtable+0  = 0x40d580 (deleting destructor)
//   vtable+4  = 0x40d0f0 (ElementCommand: list2 0x3A payload)
//   vtable+8  = 0x40d160 (draw: triangle strip, XYZ|DIFFUSE, no texture)
//   vtable+0xc= 0x40b540 (empty: no second/override pass)
class EffectElementRing : public EffectElement
{
public:
    EffectElementRing();
    virtual BOOL Setup(BYTE* chunk);
    virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                float uvOffU, float uvOffV,
                                IDirect3DTexture9* overrideTex,
                                const float* texColor, const float* texParam,
                                const float* particleWeights,
                                bool bindOwnTexture = true);
    virtual BOOL ElementCommand(DWORD arg);

    int   m_sides;        // ring+0x08 (default 8)
    float m_radius[3];    // ring+0x0c, +0x10, +0x14
    DWORD m_ringColor[3]; // ring+0x18, +0x1c, +0x20 (ARGB)
};
