#pragma once

#include "palladium.h"

using Microsoft::WRL::ComPtr;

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
    GfxTexture* CreateTextureFromDat(LPSTR dat, size_t datBytes, BYTE flags);

private:
    enum
    {
        GFX_LAYOUT_COUNT = 3,
        GFX_BLEND_COUNT  = 5,
        GFX_DEPTH_COUNT  = 4
    };

    struct DynamicVertexBuffer
    {
        ComPtr<ID3D11Buffer> buffer;
        UINT capacityBytes;
        DynamicVertexBuffer() : capacityBytes(0) {}
    };

    // Pipeline bindings captured by BeginGroup and restored by EndGroup.
    struct StateSnapshot
    {
        ComPtr<ID3D11BlendState>         blendState;
        FLOAT                            blendFactor[4];
        UINT                             sampleMask;
        ComPtr<ID3D11DepthStencilState>  depthStencilState;
        UINT                             stencilRef;
        ComPtr<ID3D11RasterizerState>    rasterizerState;
        UINT                             viewportCount;
        D3D11_VIEWPORT                   viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
        ComPtr<ID3D11InputLayout>        inputLayout;
        D3D11_PRIMITIVE_TOPOLOGY         topology;
        ComPtr<ID3D11Buffer>             vertexBuffer;
        UINT                             vertexStride;
        UINT                             vertexOffset;
        ComPtr<ID3D11VertexShader>       vertexShader;
        ComPtr<ID3D11PixelShader>        pixelShader;
        ComPtr<ID3D11Buffer>             vsConstantBuffer;
        ComPtr<ID3D11Buffer>             psConstantBuffer;
        ComPtr<ID3D11ShaderResourceView> psShaderResource;
        ComPtr<ID3D11SamplerState>       psSampler;

        StateSnapshot()
            : sampleMask(0), stencilRef(0), viewportCount(0),
              topology(D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED),
              vertexStride(0), vertexOffset(0)
        {
            ZeroMemory(blendFactor, sizeof(blendFactor));
            ZeroMemory(viewports, sizeof(viewports));
        }
    };

    static UINT LayoutStride(int layout);
    bool CompileShaders(ID3DBlob** outVS, ID3DBlob** outVSNoUv, ID3DBlob** outPS,
                        ID3DBlob** outPSColor);
    bool CreateInputLayouts(ID3DBlob* vsBytecode, ID3DBlob* vsNoUvBytecode);
    bool CreateStates();
    bool CreateWhiteTexture();
    bool CreateDefaultGrayTexture();
    bool CreateConstantBuffer();
    bool UploadViewProj();
    bool EnsureVertexBuffer(int layout, UINT requiredBytes);
    void SaveBindings();
    void RestoreBindings();
    void ReleaseSnapshot();

    ComPtr<ID3D11Device>        m_device;
    ComPtr<ID3D11DeviceContext> m_context;
    bool                        m_initialized;

    ComPtr<ID3D11VertexShader>  m_vs;
    ComPtr<ID3D11VertexShader>  m_vsNoUv; // GFX_LAYOUT_COLOR: no TEXCOORD input, uv = 0
    ComPtr<ID3D11PixelShader>   m_ps;
    ComPtr<ID3D11PixelShader>   m_psColor; // no-texture pass-through (vertex color)
    ComPtr<ID3D11InputLayout>   m_inputLayouts[GFX_LAYOUT_COUNT];

    ComPtr<ID3D11BlendState>        m_blendStates[GFX_BLEND_COUNT];
    ComPtr<ID3D11DepthStencilState> m_depthStates[GFX_DEPTH_COUNT];
    ComPtr<ID3D11RasterizerState>   m_rasterState;
    ComPtr<ID3D11SamplerState>      m_samplerState;

    ComPtr<ID3D11ShaderResourceView> m_whiteSRV;
    ComPtr<ID3D11ShaderResourceView> m_defaultGraySRV;
    ComPtr<ID3D11Buffer>             m_cbViewProj;
    DynamicVertexBuffer              m_vb[GFX_LAYOUT_COUNT];

    D3DXMATRIX m_view;
    D3DXMATRIX m_proj;

    int           m_groupDepth;
    // AltanaView group flag 0x100000 binds its 4x4 RGBA(128,128,128,32)
    // fallback texture before the element draw (DAT_0045d53c).
    bool          m_defaultTextureActive;
    StateSnapshot m_snapshot;
};
