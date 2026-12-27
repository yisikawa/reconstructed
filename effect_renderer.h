#pragma once

#include "palladium.h"

// Device-injected Direct3D 11 effect renderer.
// Owns shaders, input layouts, state objects, dynamic vertex buffers (one per
// vertex layout), the view/projection constant buffer, a 1x1 white SRV and the
// group binding snapshot. The host injects ID3D11Device / ID3D11DeviceContext
// via Initialize() and drives the renderer through the free functions declared
// in palladium.h.
class EffectRenderer
{
public:
    EffectRenderer();
    ~EffectRenderer();

    bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context);
    void Shutdown();
    bool IsInitialized() const { return m_initialized; }

    void SetViewProj(const D3DXMATRIX& view, const D3DXMATRIX& proj);
    const D3DXMATRIX& GetView() const { return m_view; }
    const D3DXMATRIX& GetProj() const { return m_proj; }

    void BeginGroup();
    void SetGroupStates(DWORD groupFlags, DWORD blendFlags, bool overridePass);
    void EndGroup();

    bool DrawPrimitives(GfxVertexLayout layout, GfxTexture* texture,
                        const void* vertices, UINT vertexCount, UINT stride,
                        D3D11_PRIMITIVE_TOPOLOGY topology);
    GfxTexture* CreateTextureFromDat(LPSTR dat);

private:
    enum
    {
        GFX_LAYOUT_COUNT = 3,
        GFX_BLEND_COUNT  = 5,
        GFX_DEPTH_COUNT  = 4
    };

    struct DynamicVertexBuffer
    {
        ID3D11Buffer* buffer;
        UINT capacityBytes;
    };

    // Pipeline bindings captured by BeginGroup and restored by EndGroup.
    struct StateSnapshot
    {
        ID3D11BlendState*         blendState;
        FLOAT                     blendFactor[4];
        UINT                      sampleMask;
        ID3D11DepthStencilState*  depthStencilState;
        UINT                      stencilRef;
        ID3D11RasterizerState*    rasterizerState;
        UINT                      viewportCount;
        D3D11_VIEWPORT            viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
        ID3D11InputLayout*        inputLayout;
        D3D11_PRIMITIVE_TOPOLOGY  topology;
        ID3D11Buffer*             vertexBuffer;
        UINT                      vertexStride;
        UINT                      vertexOffset;
        ID3D11VertexShader*       vertexShader;
        ID3D11PixelShader*        pixelShader;
        ID3D11Buffer*             vsConstantBuffer;
        ID3D11Buffer*             psConstantBuffer;
        ID3D11ShaderResourceView* psShaderResource;
        ID3D11SamplerState*       psSampler;
    };

    static UINT LayoutStride(int layout);
    bool CompileShaders(ID3DBlob** outVS, ID3DBlob** outVSNoUv, ID3DBlob** outPS);
    bool CreateInputLayouts(ID3DBlob* vsBytecode, ID3DBlob* vsNoUvBytecode);
    bool CreateStates();
    bool CreateWhiteTexture();
    bool CreateConstantBuffer();
    bool UploadViewProj();
    bool EnsureVertexBuffer(int layout, UINT requiredBytes);
    void SaveBindings();
    void RestoreBindings();
    void ReleaseSnapshot();

    ID3D11Device*        m_device;
    ID3D11DeviceContext* m_context;
    bool                 m_initialized;

    ID3D11VertexShader*  m_vs;
    ID3D11VertexShader*  m_vsNoUv; // GFX_LAYOUT_COLOR: no TEXCOORD input, uv = 0
    ID3D11PixelShader*   m_ps;
    ID3D11InputLayout*   m_inputLayouts[GFX_LAYOUT_COUNT];

    ID3D11BlendState*        m_blendStates[GFX_BLEND_COUNT];
    ID3D11DepthStencilState* m_depthStates[GFX_DEPTH_COUNT];
    ID3D11RasterizerState*   m_rasterState;
    ID3D11SamplerState*      m_samplerState;

    ID3D11ShaderResourceView* m_whiteSRV;
    ID3D11Buffer*             m_cbViewProj;
    DynamicVertexBuffer       m_vb[GFX_LAYOUT_COUNT];

    D3DXMATRIX m_view;
    D3DXMATRIX m_proj;

    int           m_groupDepth;
    StateSnapshot m_snapshot;
};
