#include "effect_renderer.h"
#include <d3dcompiler.h>
#include <vector>

EffectRenderer* g_pEffectRenderer = NULL;

TextureCache g_textureCache;

// -----------------------------------------------------------------------------
// Embedded HLSL (compiled at runtime with D3DCompile)
// -----------------------------------------------------------------------------
static const char kEffectVS[] =
    "cbuffer cbViewProj : register(b0)\n"
    "{\n"
    "    row_major float4x4 matView;\n"
    "    row_major float4x4 matProj;\n"
    "};\n"
    "\n"
    "struct VSInput\n"
    "{\n"
    "    float3 pos   : POSITION;\n"
    "    float4 color : COLOR;\n"
    "#ifndef GFX_COLOR_ONLY_LAYOUT\n"
    "    float2 uv    : TEXCOORD0;\n"
    "#endif\n"
    "};\n"
    "\n"
    "struct VSOutput\n"
    "{\n"
    "    float4 pos   : SV_POSITION;\n"
    "    float4 color : COLOR;\n"
    "    float2 uv    : TEXCOORD0;\n"
    "};\n"
    "\n"
    "VSOutput VSMain(VSInput input)\n"
    "{\n"
    "    VSOutput output;\n"
    "    output.pos = mul(mul(float4(input.pos, 1.0), matView), matProj);\n"
    "    output.color = input.color;\n"
    "#ifdef GFX_COLOR_ONLY_LAYOUT\n"
    "    output.uv = float2(0.0, 0.0);\n"
    "#else\n"
    "    output.uv = input.uv;\n"
    "#endif\n"
    "    return output;\n"
    "}\n";

// RingVertex (GFX_LAYOUT_COLOR) has no texture coordinates. D3D11 requires
// every VS input signature element to be present in the input layout, so the
// color-only layout uses a VS variant that omits TEXCOORD0 and outputs uv = 0.
static const D3D_SHADER_MACRO kColorOnlyLayoutDefines[] = {
    { "GFX_COLOR_ONLY_LAYOUT", "1" },
    { NULL, NULL }
};

static const D3D_SHADER_MACRO kNoTextureDefines[] = {
    { "GFX_NO_TEXTURE", "1" },
    { NULL, NULL }
};

static const char kEffectPS[] =
    "Texture2D tex : register(t0);\n"
    "SamplerState samp : register(s0);\n"
    "\n"
    "struct PSInput\n"
    "{\n"
    "    float4 pos   : SV_POSITION;\n"
    "    float4 color : COLOR;\n"
    "    float2 uv    : TEXCOORD0;\n"
    "};\n"
    "\n"
    "float4 FfModulate2X(float4 arg1, float4 arg2)\n"
    "{\n"
    "    return saturate(arg1 * arg2 * 2.0);\n"
    "}\n"
    "\n"
    "float4 FfModulate4X(float4 arg1, float4 arg2)\n"
    "{\n"
    "    return saturate(arg1 * arg2 * 4.0);\n"
    "}\n"
    "\n"
    "float4 PSMain(PSInput input) : SV_TARGET\n"
    "{\n"
    "#ifdef GFX_NO_TEXTURE\n"
    "    // No texture bound (e.g. ElementRing): the fixed-function texture\n"
    "    // stage is inactive, so output the interpolated vertex color directly.\n"
    "    return saturate(input.color);\n"
    "#else\n"
    "    float4 diffuse = input.color;\n"
    "    float4 textureValue = tex.Sample(samp, input.uv);\n"
    "    float4 next;\n"
    "    // AltanaView 0x4089d0 / 0x40b850 (Texture=1):\n"
    "    // COLOROP = MODULATE2X (COLORARG1 = TEXTURE, COLORARG2 = DIFFUSE)\n"
    "    next.rgb = FfModulate2X(textureValue, diffuse).rgb;\n"
    "    // ALPHAOP = MODULATE4X (ALPHAARG1 = TEXTURE, ALPHAARG2 = DIFFUSE)\n"
    "    next.a   = FfModulate4X(textureValue, diffuse).a;\n"
    "    return next;\n"
    "#endif\n"
    "}\n";

static const UINT kViewProjCBytes = sizeof(D3DXMATRIX) * 2;
static const UINT kInitialVBCapacity = 4096;

// Blend state indices (must match the order in CreateStates()).
enum
{
    BLEND_DISABLED                = 0, // blend off
    BLEND_SRCALPHA_INVSRCALPHA    = 1, // SRCALPHA / INVSRCALPHA / ADD
    BLEND_SRCALPHA_ONE            = 2, // SRCALPHA / ONE / ADD
    BLEND_SRCALPHA_INVSRCALPHA_RS = 3, // SRCALPHA / INVSRCALPHA / REV_SUBTRACT
    BLEND_SRCALPHA_ONE_RS         = 4  // SRCALPHA / ONE / REV_SUBTRACT
};

static int DepthStateIndex(bool zEnable, bool zWrite)
{
    return (zEnable ? 1 : 0) | (zWrite ? 2 : 0);
}

static void LogRendererFailure(const char* message)
{
    DebugPrintf("%s", message);
    LogAppend("%s\r\n", message);
}

static bool CompileShaderStage(const char* source, const D3D_SHADER_MACRO* defines,
                               const char* entryPoint, const char* target,
                               const char* stageName, ID3DBlob** outBytecode)
{
    *outBytecode = NULL;
    ID3DBlob* blob = NULL;
    ID3DBlob* errors = NULL;
    HRESULT hr = D3DCompile(source, strlen(source), "effect_renderer.hlsl",
                            defines, NULL, entryPoint, target, 0, 0, &blob, &errors);
    if (FAILED(hr) || !blob) {
        char detail[512];
        detail[0] = '\0';
        if (errors && errors->GetBufferPointer() && errors->GetBufferSize() > 0) {
            SIZE_T n = errors->GetBufferSize();
            if (n >= sizeof(detail)) n = sizeof(detail) - 1;
            memcpy(detail, errors->GetBufferPointer(), (size_t)n);
            detail[n] = '\0';
        }
        char msg[640];
        _snprintf(msg, sizeof(msg) - 1, "EffectRenderer: %s shader compile failed: %s",
                  stageName, detail);
        msg[sizeof(msg) - 1] = '\0';
        LogRendererFailure(msg);
        if (errors) errors->Release();
        if (blob) blob->Release();
        return false;
    }
    if (errors) errors->Release();
    *outBytecode = blob;
    return true;
}

// -----------------------------------------------------------------------------
// EffectRenderer
// -----------------------------------------------------------------------------
EffectRenderer::EffectRenderer()
    : m_initialized(false), m_groupDepth(0), m_defaultTextureActive(false)
{
    D3DXMatrixIdentity(&m_view);
    D3DXMatrixIdentity(&m_proj);
}

EffectRenderer::~EffectRenderer()
{
    Shutdown();
}

UINT EffectRenderer::LayoutStride(int layout)
{
    switch (layout) {
    case GFX_LAYOUT_TEXVERTEX: return 36;
    case GFX_LAYOUT_SIMPLE:    return 24;
    case GFX_LAYOUT_COLOR:     return 16;
    default:                   return 0;
    }
}

bool EffectRenderer::Initialize(ID3D11Device* device, ID3D11DeviceContext* context)
{
    if (!device || !context) return false;
    if (m_initialized) Shutdown();

    m_device = device;
    m_context = context;

    D3DXMatrixIdentity(&m_view);
    D3DXMatrixIdentity(&m_proj);
    m_groupDepth = 0;
    m_snapshot = StateSnapshot();

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> vsNoUvBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> psColorBlob;
    bool ok = CompileShaders(vsBlob.GetAddressOf(), vsNoUvBlob.GetAddressOf(),
                             psBlob.GetAddressOf(), psColorBlob.GetAddressOf());
    if (ok) {
        HRESULT hrVS = m_device->CreateVertexShader(vsBlob->GetBufferPointer(),
                                                    vsBlob->GetBufferSize(), NULL, m_vs.GetAddressOf());
        HRESULT hrVSNoUv = m_device->CreateVertexShader(vsNoUvBlob->GetBufferPointer(),
                                                        vsNoUvBlob->GetBufferSize(), NULL, m_vsNoUv.GetAddressOf());
        HRESULT hrPS = m_device->CreatePixelShader(psBlob->GetBufferPointer(),
                                                   psBlob->GetBufferSize(), NULL, m_ps.GetAddressOf());
        HRESULT hrPSColor = m_device->CreatePixelShader(psColorBlob->GetBufferPointer(),
                                                        psColorBlob->GetBufferSize(), NULL,
                                                        m_psColor.GetAddressOf());
        if (FAILED(hrVS) || FAILED(hrVSNoUv) || FAILED(hrPS) || FAILED(hrPSColor)) {
            LogRendererFailure("EffectRenderer: failed to create shader objects");
            ok = false;
        }
    }
    if (ok) ok = CreateInputLayouts(vsBlob.Get(), vsNoUvBlob.Get());
    if (ok) ok = CreateStates();
    if (ok) ok = CreateWhiteTexture();
    if (ok) ok = CreateDefaultGrayTexture();
    if (ok) ok = CreateConstantBuffer();
    if (ok) ok = UploadViewProj();
    if (!ok) {
        Shutdown();
        return false;
    }
    m_initialized = true;
    return true;
}

void EffectRenderer::Shutdown()
{
    ReleaseSnapshot();
    for (int i = 0; i < GFX_LAYOUT_COUNT; i++) {
        m_inputLayouts[i].Reset();
        m_vb[i].buffer.Reset();
        m_vb[i].capacityBytes = 0;
    }
    for (int i = 0; i < GFX_BLEND_COUNT; i++) m_blendStates[i].Reset();
    for (int i = 0; i < GFX_DEPTH_COUNT; i++) m_depthStates[i].Reset();
    m_rasterState.Reset();
    m_samplerState.Reset();
    m_whiteSRV.Reset();
    m_defaultGraySRV.Reset();
    m_defaultTextureActive = false;
    m_cbViewProj.Reset();
    m_vs.Reset();
    m_vsNoUv.Reset();
    m_ps.Reset();
    m_psColor.Reset();
    m_context.Reset();
    m_device.Reset();
    m_initialized = false;
    m_groupDepth = 0;
}

bool EffectRenderer::CompileShaders(ID3DBlob** outVS, ID3DBlob** outVSNoUv, ID3DBlob** outPS,
                                    ID3DBlob** outPSColor)
{
    *outVS = NULL;
    *outVSNoUv = NULL;
    *outPS = NULL;
    *outPSColor = NULL;
    if (!CompileShaderStage(kEffectVS, NULL, "VSMain", "vs_4_0", "vertex", outVS))
        return false;
    if (!CompileShaderStage(kEffectVS, kColorOnlyLayoutDefines, "VSMain", "vs_4_0",
                            "vertex (color-only layout)", outVSNoUv)) {
        (*outVS)->Release();
        *outVS = NULL;
        return false;
    }
    if (!CompileShaderStage(kEffectPS, NULL, "PSMain", "ps_4_0", "pixel", outPS)) {
        (*outVS)->Release();
        (*outVSNoUv)->Release();
        *outVS = NULL;
        *outVSNoUv = NULL;
        return false;
    }
    if (!CompileShaderStage(kEffectPS, kNoTextureDefines, "PSMain", "ps_4_0",
                            "pixel (no texture)", outPSColor)) {
        (*outVS)->Release();
        (*outVSNoUv)->Release();
        (*outPS)->Release();
        *outVS = NULL;
        *outVSNoUv = NULL;
        *outPS = NULL;
        return false;
    }
    return true;
}

bool EffectRenderer::CreateInputLayouts(ID3DBlob* vsBytecode, ID3DBlob* vsNoUvBytecode)
{
    if (!vsBytecode || !vsNoUvBytecode) return false;
    static const D3D11_INPUT_ELEMENT_DESC kTexVertexElements[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM,  0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    static const D3D11_INPUT_ELEMENT_DESC kSimpleElements[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM,  0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    static const D3D11_INPUT_ELEMENT_DESC kColorElements[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM,  0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };

    const void* bytecode = vsBytecode->GetBufferPointer();
    SIZE_T bytecodeSize = vsBytecode->GetBufferSize();
    const void* noUvBytecode = vsNoUvBytecode->GetBufferPointer();
    SIZE_T noUvBytecodeSize = vsNoUvBytecode->GetBufferSize();
    HRESULT hr1 = m_device->CreateInputLayout(kTexVertexElements, 3, bytecode, bytecodeSize,
                                              m_inputLayouts[GFX_LAYOUT_TEXVERTEX].GetAddressOf());
    HRESULT hr2 = m_device->CreateInputLayout(kSimpleElements, 3, bytecode, bytecodeSize,
                                              m_inputLayouts[GFX_LAYOUT_SIMPLE].GetAddressOf());
    HRESULT hr3 = m_device->CreateInputLayout(kColorElements, 2, noUvBytecode, noUvBytecodeSize,
                                              m_inputLayouts[GFX_LAYOUT_COLOR].GetAddressOf());
    if (FAILED(hr1) || FAILED(hr2) || FAILED(hr3)) {
        char msg[192];
        _snprintf(msg, sizeof(msg) - 1,
                  "EffectRenderer: failed to create input layouts (hr=%08lx/%08lx/%08lx)",
                  (unsigned long)hr1, (unsigned long)hr2, (unsigned long)hr3);
        msg[sizeof(msg) - 1] = '\0';
        LogRendererFailure(msg);
        return false;
    }
    return true;
}

static ID3D11BlendState* CreateBlendState(ID3D11Device* device, bool enable,
                                          D3D11_BLEND srcBlend, D3D11_BLEND destBlend,
                                          D3D11_BLEND_OP blendOp)
{
    D3D11_BLEND_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.RenderTarget[0].BlendEnable = enable ? TRUE : FALSE;
    desc.RenderTarget[0].SrcBlend = srcBlend;
    desc.RenderTarget[0].DestBlend = destBlend;
    desc.RenderTarget[0].BlendOp = blendOp;
    desc.RenderTarget[0].SrcBlendAlpha = srcBlend;
    desc.RenderTarget[0].DestBlendAlpha = destBlend;
    desc.RenderTarget[0].BlendOpAlpha = blendOp;
    desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ID3D11BlendState* state = NULL;
    if (FAILED(device->CreateBlendState(&desc, &state))) {
        if (state) state->Release();
        return NULL;
    }
    return state;
}

bool EffectRenderer::CreateStates()
{
    m_blendStates[BLEND_DISABLED].Attach(CreateBlendState(
        m_device.Get(), false, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD));
    m_blendStates[BLEND_SRCALPHA_INVSRCALPHA].Attach(CreateBlendState(
        m_device.Get(), true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD));
    m_blendStates[BLEND_SRCALPHA_ONE].Attach(CreateBlendState(
        m_device.Get(), true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD));
    m_blendStates[BLEND_SRCALPHA_INVSRCALPHA_RS].Attach(CreateBlendState(
        m_device.Get(), true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_REV_SUBTRACT));
    m_blendStates[BLEND_SRCALPHA_ONE_RS].Attach(CreateBlendState(
        m_device.Get(), true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_OP_REV_SUBTRACT));
    for (int i = 0; i < GFX_BLEND_COUNT; i++) {
        if (!m_blendStates[i]) {
            LogRendererFailure("EffectRenderer: failed to create blend states");
            return false;
        }
    }

    for (int i = 0; i < GFX_DEPTH_COUNT; i++) {
        bool zEnable = (i & 1) != 0;
        bool zWrite = (i & 2) != 0;
        D3D11_DEPTH_STENCIL_DESC desc;
        ZeroMemory(&desc, sizeof(desc));
        desc.DepthEnable = zEnable ? TRUE : FALSE;
        desc.DepthWriteMask = zWrite ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        desc.StencilEnable = FALSE;
        desc.StencilReadMask = D3D11_DEFAULT_STENCIL_READ_MASK;
        desc.StencilWriteMask = D3D11_DEFAULT_STENCIL_WRITE_MASK;
        desc.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        desc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
        desc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
        desc.BackFace = desc.FrontFace;
        if (FAILED(m_device->CreateDepthStencilState(&desc, m_depthStates[i].GetAddressOf()))) {
            LogRendererFailure("EffectRenderer: failed to create depth stencil states");
            return false;
        }
    }

    D3D11_RASTERIZER_DESC rasterDesc;
    ZeroMemory(&rasterDesc, sizeof(rasterDesc));
    rasterDesc.FillMode = D3D11_FILL_SOLID;
    rasterDesc.CullMode = D3D11_CULL_NONE;
    rasterDesc.FrontCounterClockwise = FALSE;
    rasterDesc.DepthBias = 0;
    rasterDesc.DepthBiasClamp = 0.0f;
    rasterDesc.SlopeScaledDepthBias = 0.0f;
    rasterDesc.DepthClipEnable = TRUE;
    rasterDesc.ScissorEnable = FALSE;
    rasterDesc.MultisampleEnable = FALSE;
    rasterDesc.AntialiasedLineEnable = FALSE;
    if (FAILED(m_device->CreateRasterizerState(&rasterDesc, m_rasterState.GetAddressOf()))) {
        LogRendererFailure("EffectRenderer: failed to create rasterizer state");
        return false;
    }

    D3D11_SAMPLER_DESC samplerDesc;
    ZeroMemory(&samplerDesc, sizeof(samplerDesc));
    samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.MipLODBias = 0.0f;
    samplerDesc.MaxAnisotropy = 1;
    samplerDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    samplerDesc.MinLOD = 0.0f;
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(m_device->CreateSamplerState(&samplerDesc, m_samplerState.GetAddressOf()))) {
        LogRendererFailure("EffectRenderer: failed to create sampler state");
        return false;
    }
    return true;
}

bool EffectRenderer::CreateWhiteTexture()
{
    DWORD whitePixel = 0xffffffffu;
    D3D11_SUBRESOURCE_DATA initData;
    ZeroMemory(&initData, sizeof(initData));
    initData.pSysMem = &whitePixel;
    initData.SysMemPitch = sizeof(DWORD);

    D3D11_TEXTURE2D_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.Width = 1;
    desc.Height = 1;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    ComPtr<ID3D11Texture2D> texture;
    HRESULT hr = m_device->CreateTexture2D(&desc, &initData, texture.GetAddressOf());
    if (FAILED(hr) || !texture) {
        LogRendererFailure("EffectRenderer: failed to create default white texture");
        return false;
    }
    hr = m_device->CreateShaderResourceView(texture.Get(), NULL, m_whiteSRV.GetAddressOf());
    if (FAILED(hr) || !m_whiteSRV) {
        LogRendererFailure("EffectRenderer: failed to create default white SRV");
        return false;
    }
    return true;
}

// AltanaView's fallback texture bound for groups with flag 0x100000
// (DAT_0045d53c): 4x4 solid A8R8G8B8 (R=128, G=128, B=128, A=32).
bool EffectRenderer::CreateDefaultGrayTexture()
{
    DWORD pixels[16];
    for (int i = 0; i < 16; i++) pixels[i] = 0x20808080u;
    D3D11_SUBRESOURCE_DATA initData;
    ZeroMemory(&initData, sizeof(initData));
    initData.pSysMem = pixels;
    initData.SysMemPitch = 4 * sizeof(DWORD);

    D3D11_TEXTURE2D_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.Width = 4;
    desc.Height = 4;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    ComPtr<ID3D11Texture2D> texture;
    HRESULT hr = m_device->CreateTexture2D(&desc, &initData, texture.GetAddressOf());
    if (FAILED(hr) || !texture) {
        LogRendererFailure("EffectRenderer: failed to create default gray texture");
        return false;
    }
    hr = m_device->CreateShaderResourceView(texture.Get(), NULL,
                                            m_defaultGraySRV.GetAddressOf());
    if (FAILED(hr) || !m_defaultGraySRV) {
        LogRendererFailure("EffectRenderer: failed to create default gray SRV");
        return false;
    }
    return true;
}

bool EffectRenderer::CreateConstantBuffer()
{
    D3D11_BUFFER_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.ByteWidth = kViewProjCBytes;
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(m_device->CreateBuffer(&desc, NULL, m_cbViewProj.GetAddressOf()))) {
        LogRendererFailure("EffectRenderer: failed to create view/projection constant buffer");
        return false;
    }
    return true;
}

bool EffectRenderer::UploadViewProj()
{
    if (!m_context || !m_cbViewProj) return false;
    D3D11_MAPPED_SUBRESOURCE mapped;
    ZeroMemory(&mapped, sizeof(mapped));
    HRESULT hr = m_context->Map(m_cbViewProj.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (FAILED(hr) || !mapped.pData) return false;
    static_assert(sizeof(D3DXMATRIX) == 64, "D3DXMATRIX must be 16 floats");
    memcpy(mapped.pData, &m_view, sizeof(D3DXMATRIX));
    memcpy((BYTE*)mapped.pData + sizeof(D3DXMATRIX), &m_proj, sizeof(D3DXMATRIX));
    m_context->Unmap(m_cbViewProj.Get(), 0);
    return true;
}

void EffectRenderer::SetViewProj(const D3DXMATRIX& view, const D3DXMATRIX& proj)
{
    m_view = view;
    m_proj = proj;
    if (m_context && m_cbViewProj) UploadViewProj();
}

bool EffectRenderer::EnsureVertexBuffer(int layout, UINT requiredBytes)
{
    if (!m_device) return false;
    if (layout < 0 || layout >= GFX_LAYOUT_COUNT) return false;
    DynamicVertexBuffer& vb = m_vb[layout];
    if (vb.buffer && vb.capacityBytes >= requiredBytes) return true;

    UINT newCapacity = vb.capacityBytes ? vb.capacityBytes : kInitialVBCapacity;
    while (newCapacity < requiredBytes) {
        if (newCapacity > 0x80000000u) { newCapacity = requiredBytes; break; }
        newCapacity *= 2;
    }

    D3D11_BUFFER_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.ByteWidth = newCapacity;
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ComPtr<ID3D11Buffer> newBuffer;
    if (FAILED(m_device->CreateBuffer(&desc, NULL, newBuffer.GetAddressOf())))
        return false;
    vb.buffer = newBuffer;
    vb.capacityBytes = newCapacity;
    return true;
}

bool EffectRenderer::DrawPrimitives(GfxVertexLayout layout, GfxTexture* texture,
                                    const void* vertices, UINT vertexCount, UINT stride,
                                    D3D11_PRIMITIVE_TOPOLOGY topology)
{
    if (!m_initialized || !m_context) return false;
    if (layout != GFX_LAYOUT_TEXVERTEX && layout != GFX_LAYOUT_SIMPLE &&
        layout != GFX_LAYOUT_COLOR) return false;
    if (!vertices || vertexCount == 0) return false;
    UINT layoutStride = LayoutStride(layout);
    if (stride != layoutStride) return false;
    if (vertexCount > 0xffffffffu / stride) return false;
    UINT bytes = vertexCount * stride;
    if (!EnsureVertexBuffer(layout, bytes)) return false;

    DynamicVertexBuffer& vb = m_vb[layout];
    D3D11_MAPPED_SUBRESOURCE mapped;
    ZeroMemory(&mapped, sizeof(mapped));
    HRESULT hr = m_context->Map(vb.buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (FAILED(hr) || !mapped.pData) return false;
    memcpy(mapped.pData, vertices, bytes);
    m_context->Unmap(vb.buffer.Get(), 0);

    const bool noTexture = (!texture && !m_defaultTextureActive);
    ID3D11ShaderResourceView* srv = texture;
    if (!srv) {
        srv = (m_defaultTextureActive && m_defaultGraySRV)
                  ? m_defaultGraySRV.Get()
                  : m_whiteSRV.Get();
    }
    UINT offset = 0;
    m_context->IASetInputLayout(m_inputLayouts[layout].Get());
    m_context->IASetVertexBuffers(0, 1, vb.buffer.GetAddressOf(), &stride, &offset);
    m_context->IASetPrimitiveTopology(topology);
    m_context->VSSetShader(layout == GFX_LAYOUT_COLOR ? m_vsNoUv.Get() : m_vs.Get(), NULL, 0);
    m_context->PSSetShader(noTexture ? m_psColor.Get() : m_ps.Get(), NULL, 0);
    m_context->VSSetConstantBuffers(0, 1, m_cbViewProj.GetAddressOf());
    m_context->PSSetShaderResources(0, 1, &srv);
    m_context->PSSetSamplers(0, 1, m_samplerState.GetAddressOf());
    m_context->Draw(vertexCount, 0);
    return true;
}

void EffectRenderer::SetGroupStates(DWORD groupFlags, DWORD blendFlags, bool overridePass)
{
    if (!m_initialized || !m_context) return;

    int blendIndex;
    bool zEnable;
    bool zWrite;
    m_defaultTextureActive = !overridePass && (groupFlags & 0x100000u) != 0;
    if (overridePass) {
        // Second (override) pass: additive destination, depth test/write off.
        blendIndex = BLEND_SRCALPHA_ONE;
        zEnable = false;
        zWrite = false;
    } else {
        bool revSubtract = (blendFlags & 2) != 0;
        bool invDest     = (blendFlags & 4) != 0;
        if (revSubtract)
            blendIndex = invDest ? BLEND_SRCALPHA_INVSRCALPHA_RS : BLEND_SRCALPHA_ONE_RS;
        else
            blendIndex = invDest ? BLEND_SRCALPHA_INVSRCALPHA : BLEND_SRCALPHA_ONE;
        zEnable = (groupFlags & 0xf) != 0xD;
        zWrite  = (groupFlags & 0x1000) != 0;
    }

    static const FLOAT kDefaultBlendFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    m_context->OMSetBlendState(m_blendStates[blendIndex].Get(), kDefaultBlendFactor, 0xffffffffu);
    m_context->OMSetDepthStencilState(m_depthStates[DepthStateIndex(zEnable, zWrite)].Get(), 0);
}

void EffectRenderer::SaveBindings()
{
    m_snapshot = StateSnapshot();
    if (!m_context) return;
    m_context->OMGetBlendState(m_snapshot.blendState.GetAddressOf(),
                               m_snapshot.blendFactor, &m_snapshot.sampleMask);
    m_context->OMGetDepthStencilState(m_snapshot.depthStencilState.GetAddressOf(),
                                      &m_snapshot.stencilRef);
    m_context->RSGetState(m_snapshot.rasterizerState.GetAddressOf());
    m_snapshot.viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    m_context->RSGetViewports(&m_snapshot.viewportCount, m_snapshot.viewports);
    m_context->IAGetInputLayout(m_snapshot.inputLayout.GetAddressOf());
    m_context->IAGetPrimitiveTopology(&m_snapshot.topology);
    m_context->IAGetVertexBuffers(0, 1, m_snapshot.vertexBuffer.GetAddressOf(),
                                  &m_snapshot.vertexStride, &m_snapshot.vertexOffset);
    m_context->VSGetShader(m_snapshot.vertexShader.GetAddressOf(), NULL, NULL);
    m_context->PSGetShader(m_snapshot.pixelShader.GetAddressOf(), NULL, NULL);
    m_context->VSGetConstantBuffers(0, 1, m_snapshot.vsConstantBuffer.GetAddressOf());
    m_context->PSGetConstantBuffers(0, 1, m_snapshot.psConstantBuffer.GetAddressOf());
    m_context->PSGetShaderResources(0, 1, m_snapshot.psShaderResource.GetAddressOf());
    m_context->PSGetSamplers(0, 1, m_snapshot.psSampler.GetAddressOf());
}

void EffectRenderer::RestoreBindings()
{
    if (m_context) {
        m_context->OMSetBlendState(m_snapshot.blendState.Get(), m_snapshot.blendFactor,
                                   m_snapshot.sampleMask);
        m_context->OMSetDepthStencilState(m_snapshot.depthStencilState.Get(), m_snapshot.stencilRef);
        m_context->RSSetState(m_snapshot.rasterizerState.Get());
        m_context->RSSetViewports(m_snapshot.viewportCount, m_snapshot.viewports);
        m_context->IASetInputLayout(m_snapshot.inputLayout.Get());
        m_context->IASetPrimitiveTopology(m_snapshot.topology);
        m_context->IASetVertexBuffers(0, 1, m_snapshot.vertexBuffer.GetAddressOf(),
                                      &m_snapshot.vertexStride, &m_snapshot.vertexOffset);
        m_context->VSSetShader(m_snapshot.vertexShader.Get(), NULL, 0);
        m_context->PSSetShader(m_snapshot.pixelShader.Get(), NULL, 0);
        m_context->VSSetConstantBuffers(0, 1, m_snapshot.vsConstantBuffer.GetAddressOf());
        m_context->PSSetConstantBuffers(0, 1, m_snapshot.psConstantBuffer.GetAddressOf());
        m_context->PSSetShaderResources(0, 1, m_snapshot.psShaderResource.GetAddressOf());
        m_context->PSSetSamplers(0, 1, m_snapshot.psSampler.GetAddressOf());
    }
    ReleaseSnapshot();
}

void EffectRenderer::ReleaseSnapshot()
{
    m_snapshot = StateSnapshot();
}

void EffectRenderer::BeginGroup()
{
    if (!m_initialized || !m_context) return;
    if (m_groupDepth++ > 0) return;
    SaveBindings();
    // Baseline pipeline state for a group (D3D9 defaults: blend off, Z test
    // off with Z write on, cull none, linear wrap sampler). SetGroupStates
    // overrides blend/depth per group.
    static const FLOAT kDefaultBlendFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    m_context->RSSetState(m_rasterState.Get());
    m_context->OMSetBlendState(m_blendStates[BLEND_DISABLED].Get(), kDefaultBlendFactor, 0xffffffffu);
    m_context->OMSetDepthStencilState(m_depthStates[DepthStateIndex(false, true)].Get(), 0);
    m_context->PSSetSamplers(0, 1, m_samplerState.GetAddressOf());
}

void EffectRenderer::EndGroup()
{
    if (!m_initialized || !m_context) return;
    if (m_groupDepth <= 0) return;
    if (--m_groupDepth > 0) return;
    RestoreBindings();
}

bool ParseTextureDat(const BYTE* dat, size_t datBytes, BYTE flags,
                     TextureDatInfo* out)
{
    if (!dat || !out || datBytes < 0x2cu) return false;
    UINT xx = 0, yy = 0;
    memcpy(&xx, dat + 4, sizeof(xx));
    memcpy(&yy, dat + 8, sizeof(yy));
    if (xx == 0 || yy == 0 || xx > 16384 || yy > 16384) return false;

    out->flags = flags;

    // AltanaView FUN_00405b60: flag 0xA1 selects DXT1/DXT3; anything else
    // is an A8R8G8B8 palette texture.
    if (flags == 0xA1) {
        DWORD formatTag = 0;
        memcpy(&formatTag, dat + 0x28, sizeof(formatTag));
        if (formatTag != 'DXT3' && formatTag != 'DXT1') return false;
        if ((xx & 3) != 0 || (yy & 3) != 0) return false;
        size_t rowBytes = (size_t)(xx / 4) * (formatTag == 'DXT3' ? 16u : 8u);
        size_t pixelBytes = rowBytes * (size_t)(yy / 4);
        if (datBytes < 0x28u + 12u ||
            pixelBytes > datBytes - (0x28u + 12u)) return false;
        out->width = xx;
        out->height = yy;
        out->formatTag = formatTag;
        out->pixelData = dat + 0x28 + 12;
        out->pitch = (UINT)rowBytes;
        out->bitsPerPixel = 0;
        out->paletteOffset = 0;
        out->indexOffset = 0;
        return true;
    }

    if (datBytes < 16) return false;
    short bpp = 0;
    memcpy(&bpp, dat + 0x0e, sizeof(bpp));
    if (bpp != 8 && bpp != 4) return false;

    size_t paletteBytes = (1u << bpp) * 4u;
    size_t paletteOffset = 0x28u + ((flags & 0x20u) ? 4u : 0u);
    size_t rowBytes = (bpp == 8) ? (size_t)xx : (size_t)(xx >> 1);
    size_t indexBytes = rowBytes * (size_t)yy;
    if (datBytes < paletteOffset || paletteBytes > datBytes - paletteOffset)
        return false;
    size_t indexOffset = paletteOffset + paletteBytes;
    if (indexBytes > datBytes - indexOffset) return false;

    out->width = xx;
    out->height = yy;
    out->formatTag = 0;
    out->pixelData = NULL;
    out->pitch = xx * 4;
    out->bitsPerPixel = (BYTE)bpp;
    out->paletteOffset = (DWORD)paletteOffset;
    out->indexOffset = (DWORD)indexOffset;
    return true;
}

GfxTexture* EffectRenderer::CreateTextureFromDat(LPSTR dat, size_t datBytes, BYTE flags)
{
    if (!m_initialized || !m_device || !dat) return NULL;
    TextureDatInfo info;
    if (!ParseTextureDat((const BYTE*)dat, datBytes, flags, &info)) return NULL;

    const BYTE* base = (const BYTE*)dat;
    const UINT xx = info.width;
    const UINT yy = info.height;
    const DWORD formatTag = info.formatTag;
    DXGI_FORMAT dxgiFormat;
    D3D11_SUBRESOURCE_DATA initData;
    ZeroMemory(&initData, sizeof(initData));
    std::vector<BYTE> palettePixels;

    if (formatTag == 'DXT3') {
        dxgiFormat = DXGI_FORMAT_BC2_UNORM;
        initData.pSysMem = info.pixelData;
        initData.SysMemPitch = info.pitch;
    } else if (formatTag == 'DXT1') {
        dxgiFormat = DXGI_FORMAT_BC1_UNORM;
        initData.pSysMem = info.pixelData;
        initData.SysMemPitch = info.pitch;
    } else {
        size_t indexBytes = (size_t)xx * (size_t)yy;
        palettePixels.resize(indexBytes * 4);
        DWORD* pp = (DWORD*)palettePixels.data();
        const DWORD* pal = (const DWORD*)(base + info.paletteOffset);
        const BYTE* idx = base + info.indexOffset;
        if (info.bitsPerPixel == 8) {
            for (UINT jy = 0; jy < yy; jy++) {
                for (UINT jx = 0; jx < xx; jx++) {
                    pp[(yy - jy - 1) * xx + jx] = pal[idx[(size_t)jy * xx + jx]];
                }
            }
        } else {
            UINT pairs = xx >> 1;
            for (UINT jy = 0; jy < yy; jy++) {
                const BYTE* row = idx + (size_t)jy * pairs;
                for (UINT jx = 0; jx < pairs; jx++) {
                    BYTE b = row[jx];
                    DWORD* dst = pp + (size_t)(yy - jy - 1) * xx + jx * 2;
                    dst[0] = pal[b >> 4];
                    dst[1] = pal[b & 0x0f];
                }
            }
        }
        dxgiFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        initData.pSysMem = palettePixels.data();
        initData.SysMemPitch = xx * 4;
    }

    D3D11_TEXTURE2D_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.Width = xx;
    desc.Height = yy;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = dxgiFormat;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    ComPtr<ID3D11Texture2D> texture;
    HRESULT hr = m_device->CreateTexture2D(&desc, &initData, texture.GetAddressOf());
    if (FAILED(hr) || !texture) return NULL;
    ComPtr<ID3D11ShaderResourceView> srv;
    hr = m_device->CreateShaderResourceView(texture.Get(), NULL, srv.GetAddressOf());
    if (FAILED(hr) || !srv) return NULL;
    return srv.Detach();
}

// -----------------------------------------------------------------------------
// Free functions (palladium.h). All are safe to call with no renderer
// (headless tests / before initialization): draw calls fail, state calls are
// no-ops and GetEffectViewMatrix falls back to the fixed Altana camera.
// -----------------------------------------------------------------------------
bool GfxIsReady()
{
    return g_pEffectRenderer != NULL && g_pEffectRenderer->IsInitialized();
}

void GfxSetViewProj(const D3DXMATRIX* view, const D3DXMATRIX* proj)
{
    if (!GfxIsReady()) return;
    if (!view && !proj) return;
    D3DXMATRIX v = view ? *view : g_pEffectRenderer->GetView();
    D3DXMATRIX p = proj ? *proj : g_pEffectRenderer->GetProj();
    g_pEffectRenderer->SetViewProj(v, p);
}

// AltanaView fixed camera (captured runtime matrices).
bool BuildAltanaCamera(D3DXMATRIX* outView, D3DXMATRIX* outProj)
{
    D3DXVECTOR3 eye(3.752995f, -1.49013f, 0.678575f);
    D3DXVECTOR3 fwd(-0.938802f, 0.20173f, -0.279194f);
    D3DXVECTOR3 at = eye + fwd;
    D3DXVECTOR3 up(-0.193363f, -0.979449f, -0.057504f);
    if (outView) D3DXMatrixLookAtRH(outView, &eye, &at, &up);
    if (outProj) D3DXMatrixPerspectiveFovRH(outProj, 1.0f, 800.0f / 600.0f, 0.125f, 64.0f);
    return true;
}

bool GetEffectViewMatrix(D3DXMATRIX* outView)
{
    if (!outView) return false;
    if (GfxIsReady()) {
        *outView = g_pEffectRenderer->GetView();
        return true;
    }
    D3DXMATRIX proj;
    return BuildAltanaCamera(outView, &proj);
}

void GetDefaultCameraForward(float out[3])
{
    if (!out) return;
    out[0] = -0.938802f;
    out[1] = 0.20173f;
    out[2] = -0.279194f;
}

void GfxBeginGroup()
{
    if (!GfxIsReady()) return;
    g_pEffectRenderer->BeginGroup();
}

void GfxSetGroupStates(DWORD groupFlags, DWORD blendFlags, bool overridePass)
{
    if (!GfxIsReady()) return;
    g_pEffectRenderer->SetGroupStates(groupFlags, blendFlags, overridePass);
}

void GfxEndGroup()
{
    if (!GfxIsReady()) return;
    g_pEffectRenderer->EndGroup();
}

bool GfxDrawPrimitives(GfxVertexLayout layout, GfxTexture* texture,
                       const void* vertices, UINT vertexCount, UINT stride,
                       D3D11_PRIMITIVE_TOPOLOGY topology)
{
    if (!GfxIsReady()) return false;
    return g_pEffectRenderer->DrawPrimitives(layout, texture, vertices, vertexCount,
                                             stride, topology);
}

GfxTexture* CreateTextureFromDat(LPSTR dat, size_t datBytes, BYTE flags)
{
    if (!GfxIsReady() || !dat) return NULL;
    return g_pEffectRenderer->CreateTextureFromDat(dat, datBytes, flags);
}

// -----------------------------------------------------------------------------
// Texture cache (replaces the D3D9 implementation that lived in d3d_gfx.cpp)
// -----------------------------------------------------------------------------
GfxTexture* CreatTex(LPSTR dat, size_t datBytes, BYTE flags)
{
    return CreateTextureFromDat(dat, datBytes, flags);
}

void TextureCache::Clear()
{
    m_entries.clear();
}

GfxTexture* TextureCache::Find(const void* id16) const
{
    if (!id16) return NULL;
    for (size_t i = 0; i < m_entries.size(); i++) {
        if (EqualId16NoCase(id16, m_entries[i].id))
            return m_entries[i].tex.Get();
    }
    return NULL;
}

bool TextureCache::Register(BYTE* payload, size_t payloadBytes)
{
    if (!payload || payloadBytes <= 0x11 || m_entries.size() >= MAX_TEXTURES)
        return false;
    Entry entry;
    memcpy(entry.id, payload + 1, 16);
    entry.tex.Attach(CreatTex((LPSTR)(payload + 0x11), payloadBytes - 0x11,
                              payload[0]));
    if (!entry.tex) return false;
    m_entries.push_back(std::move(entry));
    return true;
}

GfxTexture* FindCachedTexture(const void* id16)
{
    return g_textureCache.Find(id16);
}

// register a DAT chunk of type 0x20 into the global texture cache.
// Parameter is the chunk payload (chunk + 0x10): IMGINFO { BYTE flg; char id[16]; ... }
BOOL RegisterTextureChunk(BYTE* payload, size_t payloadBytes)
{
    return g_textureCache.Register(payload, payloadBytes) ? TRUE : FALSE;
}

// Resolve an ElementA/B/C texture by its 16-byte ID. AltanaView
// FUN_004059a0 looks the name up in the DAT context the element chunk came
// from and lazily creates the texture from that context's type 0x20 chunk.
// Palladium only pre-registers the current DAT's type 0x20 chunks, so shared
// DAT textures (e.g. Fire III hit7 -> "hit3    hit30   ") need this fallback.
GfxTexture* ResolveElementTexture(FFXIFile* sourceFile, const void* id16)
{
    if (!id16) return NULL;
    GfxTexture* tex = FindCachedTexture(id16);
    if (tex) return tex;

    BYTE* payload = NULL;
    size_t payloadBytes = 0;
    if (sourceFile)
        payload = FindTextureChunkById16(sourceFile, id16, &payloadBytes);
    if (!payload && sourceFile != &g_effectFile)
        payload = FindTextureChunkById16(&g_effectFile, id16, &payloadBytes);
    if (!payload && g_sharedReady && sourceFile != &g_sharedFile)
        payload = FindTextureChunkById16(&g_sharedFile, id16, &payloadBytes);
    if (!payload || payloadBytes <= 0x11) return NULL;

    tex = FindCachedTexture(payload + 1);
    if (tex) return tex;
    if (!GfxIsReady()) return NULL;
    if (!RegisterTextureChunk(payload, payloadBytes)) return NULL;
    return FindCachedTexture(payload + 1);
}
