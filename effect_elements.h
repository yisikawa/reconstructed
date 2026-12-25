#pragma once

#include "palladium.h"

class EffectElement
{
public:
    EffectElement() : m_color(0xFFFFFFFF), m_uvU(0.0f), m_uvV(0.0f), m_child(NULL), m_sourceFile(NULL) {}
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
    virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                float uvOffU, float uvOffV,
                                IDirect3DTexture9* overrideTex,
                                const float* texColor, const float* texParam) = 0;
    // Legacy entry point: draws with the element's own color / UV / textures.
    virtual BOOL Draw(float t)
    {
        return DrawWithParams(NULL, t, m_color, m_uvU, m_uvV, NULL, NULL, NULL);
    }
    virtual BOOL ReleaseChild() { return TRUE; }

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
                                const float* texColor, const float* texParam);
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
                                const float* texColor, const float* texParam);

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
    EffectElementC() : m_chunk(NULL), m_chunkSize(0), m_w28(0), m_w2a(0), m_w2c(0), m_w2e(0),
                       m_colors(NULL), m_indices(NULL), m_uvs(NULL), m_triCount(0),
                       m_posA(NULL), m_posB(NULL), m_pTex(NULL) {}
    virtual BOOL Setup(BYTE* chunk);
    virtual BOOL DrawWithParams(const D3DMATRIX* world, float t, DWORD colorMul,
                                float uvOffU, float uvOffV,
                                IDirect3DTexture9* overrideTex,
                                const float* texColor, const float* texParam);
    virtual BOOL ReleaseChild() { return TRUE; }

    BYTE*  m_chunk;     // +0x24
    int    m_chunkSize; // DATHEAD.next * 16 (for safety bounds check)
    WORD   m_w28;       // +0x28
    WORD   m_w2a;       // +0x2a
    WORD   m_w2c;       // +0x2c
    WORD   m_w2e;       // +0x2e
    DWORD* m_colors;    // +0x30
    WORD*  m_indices;   // +0x34
    float* m_uvs;       // +0x38
    WORD   m_triCount;  // +0x3c
    float* m_posA;      // +0x40
    float* m_posB;      // +0x44
    IDirect3DTexture9* m_pTex; // +0x14
};
