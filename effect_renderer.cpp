#include "effect_renderer.h"
#include <d3dcompiler.h>
#include <vector>

EffectRenderer* g_pEffectRenderer = NULL;

TexCacheEntry g_texCache[MAX_TEXTURES];
int           g_texCount = 0;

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
    "    float4 diffuse = input.color;\n"
    "    float4 textureValue = tex.Sample(samp, input.uv);\n"
    "    float4 next;\n"
    "    // AltanaView 0x4089d0 / 0x40b850 (Texture=1):\n"
    "    // COLOROP = MODULATE2X (COLORARG1 = TEXTURE, COLORARG2 = DIFFUSE)\n"
    "    next.rgb = FfModulate2X(textureValue, diffuse).rgb;\n"
    "    // ALPHAOP = MODULATE4X (ALPHAARG1 = TEXTURE, ALPHAARG2 = DIFFUSE)\n"
    "    next.a   = FfModulate4X(textureValue, diffuse).a;\n"
    "    return next;\n"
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
    : m_device(NULL), m_context(NULL), m_initialized(false),
      m_vs(NULL), m_vsNoUv(NULL), m_ps(NULL),
      m_rasterState(NULL), m_samplerState(NULL),
      m_whiteSRV(NULL), m_cbViewProj(NULL),
      m_groupDepth(0)
{
    for (int i = 0; i < GFX_LAYOUT_COUNT; i++) {
        m_inputLayouts[i] = NULL;
        m_vb[i].buffer = NULL;
        m_vb[i].capacityBytes = 0;
    }
    for (int i = 0; i < GFX_BLEND_COUNT; i++) m_blendStates[i] = NULL;
    for (int i = 0; i < GFX_DEPTH_COUNT; i++) m_depthStates[i] = NULL;
    D3DXMatrixIdentity(&m_view);
    D3DXMatrixIdentity(&m_proj);
    ZeroMemory(&m_snapshot, sizeof(m_snapshot));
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
    m_device->AddRef();
    m_context = context;
    m_context->AddRef();

    D3DXMatrixIdentity(&m_view);
    D3DXMatrixIdentity(&m_proj);
    m_groupDepth = 0;
    ZeroMemory(&m_snapshot, sizeof(m_snapshot));

    ID3DBlob* vsBlob = NULL;
    ID3DBlob* vsNoUvBlob = NULL;
    ID3DBlob* psBlob = NULL;
    bool ok = CompileShaders(&vsBlob, &vsNoUvBlob, &psBlob);
    if (ok) {
        HRESULT hrVS = m_device->CreateVertexShader(vsBlob->GetBufferPointer(),
                                                    vsBlob->GetBufferSize(), NULL, &m_vs);
        HRESULT hrVSNoUv = m_device->CreateVertexShader(vsNoUvBlob->GetBufferPointer(),
                                                        vsNoUvBlob->GetBufferSize(), NULL, &m_vsNoUv);
        HRESULT hrPS = m_device->CreatePixelShader(psBlob->GetBufferPointer(),
                                                   psBlob->GetBufferSize(), NULL, &m_ps);
        if (FAILED(hrVS) || FAILED(hrVSNoUv) || FAILED(hrPS)) {
            LogRendererFailure("EffectRenderer: failed to create shader objects");
            ok = false;
        }
    }
    if (ok) ok = CreateInputLayouts(vsBlob, vsNoUvBlob);
    if (vsBlob) vsBlob->Release();
    if (vsNoUvBlob) vsNoUvBlob->Release();
    if (psBlob) psBlob->Release();
    if (ok) ok = CreateStates();
    if (ok) ok = CreateWhiteTexture();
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
        if (m_inputLayouts[i]) { m_inputLayouts[i]->Release(); m_inputLayouts[i] = NULL; }
        if (m_vb[i].buffer) { m_vb[i].buffer->Release(); m_vb[i].buffer = NULL; }
        m_vb[i].capacityBytes = 0;
    }
    for (int i = 0; i < GFX_BLEND_COUNT; i++) {
        if (m_blendStates[i]) { m_blendStates[i]->Release(); m_blendStates[i] = NULL; }
    }
    for (int i = 0; i < GFX_DEPTH_COUNT; i++) {
        if (m_depthStates[i]) { m_depthStates[i]->Release(); m_depthStates[i] = NULL; }
    }
    if (m_rasterState) { m_rasterState->Release(); m_rasterState = NULL; }
    if (m_samplerState) { m_samplerState->Release(); m_samplerState = NULL; }
    if (m_whiteSRV) { m_whiteSRV->Release(); m_whiteSRV = NULL; }
    if (m_cbViewProj) { m_cbViewProj->Release(); m_cbViewProj = NULL; }
    if (m_vs) { m_vs->Release(); m_vs = NULL; }
    if (m_vsNoUv) { m_vsNoUv->Release(); m_vsNoUv = NULL; }
    if (m_ps) { m_ps->Release(); m_ps = NULL; }
    if (m_context) { m_context->Release(); m_context = NULL; }
    if (m_device) { m_device->Release(); m_device = NULL; }
    m_initialized = false;
    m_groupDepth = 0;
}

bool EffectRenderer::CompileShaders(ID3DBlob** outVS, ID3DBlob** outVSNoUv, ID3DBlob** outPS)
{
    *outVS = NULL;
    *outVSNoUv = NULL;
    *outPS = NULL;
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
                                              &m_inputLayouts[GFX_LAYOUT_TEXVERTEX]);
    HRESULT hr2 = m_device->CreateInputLayout(kSimpleElements, 3, bytecode, bytecodeSize,
                                              &m_inputLayouts[GFX_LAYOUT_SIMPLE]);
    HRESULT hr3 = m_device->CreateInputLayout(kColorElements, 2, noUvBytecode, noUvBytecodeSize,
                                              &m_inputLayouts[GFX_LAYOUT_COLOR]);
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
    m_blendStates[BLEND_DISABLED] = CreateBlendState(
        m_device, false, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD);
    m_blendStates[BLEND_SRCALPHA_INVSRCALPHA] = CreateBlendState(
        m_device, true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD);
    m_blendStates[BLEND_SRCALPHA_ONE] = CreateBlendState(
        m_device, true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD);
    m_blendStates[BLEND_SRCALPHA_INVSRCALPHA_RS] = CreateBlendState(
        m_device, true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_REV_SUBTRACT);
    m_blendStates[BLEND_SRCALPHA_ONE_RS] = CreateBlendState(
        m_device, true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_OP_REV_SUBTRACT);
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
        if (FAILED(m_device->CreateDepthStencilState(&desc, &m_depthStates[i]))) {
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
    if (FAILED(m_device->CreateRasterizerState(&rasterDesc, &m_rasterState))) {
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
    if (FAILED(m_device->CreateSamplerState(&samplerDesc, &m_samplerState))) {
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

    ID3D11Texture2D* texture = NULL;
    HRESULT hr = m_device->CreateTexture2D(&desc, &initData, &texture);
    if (FAILED(hr) || !texture) {
        LogRendererFailure("EffectRenderer: failed to create default white texture");
        return false;
    }
    hr = m_device->CreateShaderResourceView(texture, NULL, &m_whiteSRV);
    texture->Release();
    if (FAILED(hr) || !m_whiteSRV) {
        LogRendererFailure("EffectRenderer: failed to create default white SRV");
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
    if (FAILED(m_device->CreateBuffer(&desc, NULL, &m_cbViewProj))) {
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
    HRESULT hr = m_context->Map(m_cbViewProj, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (FAILED(hr) || !mapped.pData) return false;
    static_assert(sizeof(D3DXMATRIX) == 64, "D3DXMATRIX must be 16 floats");
    memcpy(mapped.pData, &m_view, sizeof(D3DXMATRIX));
    memcpy((BYTE*)mapped.pData + sizeof(D3DXMATRIX), &m_proj, sizeof(D3DXMATRIX));
    m_context->Unmap(m_cbViewProj, 0);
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
    ID3D11Buffer* newBuffer = NULL;
    if (FAILED(m_device->CreateBuffer(&desc, NULL, &newBuffer))) return false;
    if (vb.buffer) vb.buffer->Release();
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
    HRESULT hr = m_context->Map(vb.buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (FAILED(hr) || !mapped.pData) return false;
    memcpy(mapped.pData, vertices, bytes);
    m_context->Unmap(vb.buffer, 0);

    ID3D11ShaderResourceView* srv = texture ? texture : m_whiteSRV;
    UINT offset = 0;
    m_context->IASetInputLayout(m_inputLayouts[layout]);
    m_context->IASetVertexBuffers(0, 1, &vb.buffer, &stride, &offset);
    m_context->IASetPrimitiveTopology(topology);
    m_context->VSSetShader(layout == GFX_LAYOUT_COLOR ? m_vsNoUv : m_vs, NULL, 0);
    m_context->PSSetShader(m_ps, NULL, 0);
    m_context->VSSetConstantBuffers(0, 1, &m_cbViewProj);
    m_context->PSSetShaderResources(0, 1, &srv);
    m_context->PSSetSamplers(0, 1, &m_samplerState);
    m_context->Draw(vertexCount, 0);
    return true;
}

void EffectRenderer::SetGroupStates(DWORD groupFlags, DWORD blendFlags, bool overridePass)
{
    if (!m_initialized || !m_context) return;

    int blendIndex;
    bool zEnable;
    bool zWrite;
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
    m_context->OMSetBlendState(m_blendStates[blendIndex], kDefaultBlendFactor, 0xffffffffu);
    m_context->OMSetDepthStencilState(m_depthStates[DepthStateIndex(zEnable, zWrite)], 0);
}

void EffectRenderer::SaveBindings()
{
    ZeroMemory(&m_snapshot, sizeof(m_snapshot));
    if (!m_context) return;
    m_context->OMGetBlendState(&m_snapshot.blendState, m_snapshot.blendFactor, &m_snapshot.sampleMask);
    m_context->OMGetDepthStencilState(&m_snapshot.depthStencilState, &m_snapshot.stencilRef);
    m_context->RSGetState(&m_snapshot.rasterizerState);
    m_snapshot.viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    m_context->RSGetViewports(&m_snapshot.viewportCount, m_snapshot.viewports);
    m_context->IAGetInputLayout(&m_snapshot.inputLayout);
    m_context->IAGetPrimitiveTopology(&m_snapshot.topology);
    m_context->IAGetVertexBuffers(0, 1, &m_snapshot.vertexBuffer,
                                  &m_snapshot.vertexStride, &m_snapshot.vertexOffset);
    m_context->VSGetShader(&m_snapshot.vertexShader, NULL, NULL);
    m_context->PSGetShader(&m_snapshot.pixelShader, NULL, NULL);
    m_context->VSGetConstantBuffers(0, 1, &m_snapshot.vsConstantBuffer);
    m_context->PSGetConstantBuffers(0, 1, &m_snapshot.psConstantBuffer);
    m_context->PSGetShaderResources(0, 1, &m_snapshot.psShaderResource);
    m_context->PSGetSamplers(0, 1, &m_snapshot.psSampler);
}

void EffectRenderer::RestoreBindings()
{
    if (m_context) {
        m_context->OMSetBlendState(m_snapshot.blendState, m_snapshot.blendFactor,
                                   m_snapshot.sampleMask);
        m_context->OMSetDepthStencilState(m_snapshot.depthStencilState, m_snapshot.stencilRef);
        m_context->RSSetState(m_snapshot.rasterizerState);
        m_context->RSSetViewports(m_snapshot.viewportCount, m_snapshot.viewports);
        m_context->IASetInputLayout(m_snapshot.inputLayout);
        m_context->IASetPrimitiveTopology(m_snapshot.topology);
        m_context->IASetVertexBuffers(0, 1, &m_snapshot.vertexBuffer,
                                      &m_snapshot.vertexStride, &m_snapshot.vertexOffset);
        m_context->VSSetShader(m_snapshot.vertexShader, NULL, 0);
        m_context->PSSetShader(m_snapshot.pixelShader, NULL, 0);
        m_context->VSSetConstantBuffers(0, 1, &m_snapshot.vsConstantBuffer);
        m_context->PSSetConstantBuffers(0, 1, &m_snapshot.psConstantBuffer);
        m_context->PSSetShaderResources(0, 1, &m_snapshot.psShaderResource);
        m_context->PSSetSamplers(0, 1, &m_snapshot.psSampler);
    }
    ReleaseSnapshot();
}

void EffectRenderer::ReleaseSnapshot()
{
    if (m_snapshot.blendState) m_snapshot.blendState->Release();
    if (m_snapshot.depthStencilState) m_snapshot.depthStencilState->Release();
    if (m_snapshot.rasterizerState) m_snapshot.rasterizerState->Release();
    if (m_snapshot.inputLayout) m_snapshot.inputLayout->Release();
    if (m_snapshot.vertexBuffer) m_snapshot.vertexBuffer->Release();
    if (m_snapshot.vertexShader) m_snapshot.vertexShader->Release();
    if (m_snapshot.pixelShader) m_snapshot.pixelShader->Release();
    if (m_snapshot.vsConstantBuffer) m_snapshot.vsConstantBuffer->Release();
    if (m_snapshot.psConstantBuffer) m_snapshot.psConstantBuffer->Release();
    if (m_snapshot.psShaderResource) m_snapshot.psShaderResource->Release();
    if (m_snapshot.psSampler) m_snapshot.psSampler->Release();
    ZeroMemory(&m_snapshot, sizeof(m_snapshot));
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
    m_context->RSSetState(m_rasterState);
    m_context->OMSetBlendState(m_blendStates[BLEND_DISABLED], kDefaultBlendFactor, 0xffffffffu);
    m_context->OMSetDepthStencilState(m_depthStates[DepthStateIndex(false, true)], 0);
    m_context->PSSetSamplers(0, 1, &m_samplerState);
}

void EffectRenderer::EndGroup()
{
    if (!m_initialized || !m_context) return;
    if (m_groupDepth <= 0) return;
    if (--m_groupDepth > 0) return;
    RestoreBindings();
}

GfxTexture* EffectRenderer::CreateTextureFromDat(LPSTR dat)
{
    if (!m_initialized || !m_device || !dat) return NULL;
    const BYTE* base = (const BYTE*)dat;
    UINT xx = *(const UINT*)(base + 4);
    UINT yy = *(const UINT*)(base + 8);
    if (xx == 0 || yy == 0 || xx > 16384 || yy > 16384) return NULL;

    DWORD formatTag = *(const DWORD*)(base + 0x28);
    DXGI_FORMAT dxgiFormat;
    D3D11_SUBRESOURCE_DATA initData;
    ZeroMemory(&initData, sizeof(initData));
    std::vector<BYTE> palettePixels;

    if (formatTag == 'DXT3') {
        if ((xx & 3) != 0 || (yy & 3) != 0) return NULL;
        UINT rowBytes = (xx / 4) * 16;
        dxgiFormat = DXGI_FORMAT_BC2_UNORM;
        initData.pSysMem = base + 0x28 + 12;
        initData.SysMemPitch = rowBytes;
    } else if (formatTag == 'DXT1') {
        if ((xx & 3) != 0 || (yy & 3) != 0) return NULL;
        UINT rowBytes = (xx / 4) * 8;
        dxgiFormat = DXGI_FORMAT_BC1_UNORM;
        initData.pSysMem = base + 0x28 + 12;
        initData.SysMemPitch = rowBytes;
    } else {
        palettePixels.resize((size_t)xx * yy * 4);
        DWORD* pp = (DWORD*)palettePixels.data();
        const DWORD* pal = (const DWORD*)(base + 0x28);
        const BYTE* idx = base + 0x28 + 0x400;
        for (UINT jy = 0; jy < yy; jy++) {
            for (UINT jx = 0; jx < xx; jx++) {
                pp[(yy - jy - 1) * xx + jx] = pal[idx[jy * xx + jx]];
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

    ID3D11Texture2D* texture = NULL;
    HRESULT hr = m_device->CreateTexture2D(&desc, &initData, &texture);
    if (FAILED(hr) || !texture) return NULL;
    ID3D11ShaderResourceView* srv = NULL;
    hr = m_device->CreateShaderResourceView(texture, NULL, &srv);
    texture->Release();
    if (FAILED(hr) || !srv) return NULL;
    return srv;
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

GfxTexture* CreateTextureFromDat(LPSTR dat)
{
    if (!GfxIsReady() || !dat) return NULL;
    return g_pEffectRenderer->CreateTextureFromDat(dat);
}

// -----------------------------------------------------------------------------
// Texture cache (replaces the D3D9 implementation that lived in d3d_gfx.cpp)
// -----------------------------------------------------------------------------
GfxTexture* CreatTex(LPSTR dat)
{
    return CreateTextureFromDat(dat);
}

GfxTexture* FindCachedTexture(const void* id16)
{
    if (!id16) return NULL;
    for (int i = 0; i < g_texCount; i++) {
        if (EqualId16NoCase(id16, g_texCache[i].id))
            return g_texCache[i].pTex;
    }
    return NULL;
}

// register a DAT chunk of type 0x20 into the global texture cache.
// Parameter is the chunk payload (chunk + 0x10): IMGINFO { BYTE flg; char id[16]; ... }
BOOL RegisterTextureChunk(BYTE* payload)
{
    if (!payload || g_texCount >= MAX_TEXTURES) return FALSE;
    TexCacheEntry& e = g_texCache[g_texCount];
    memcpy(e.id, payload + 1, 16);
    e.used = 0;
    e.pTex = CreatTex((LPSTR)(payload + 0x11));
    if (!e.pTex) return FALSE;
    g_texCount++;
    return TRUE;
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
    if (sourceFile) payload = FindTextureChunkById16(sourceFile, id16);
    if (!payload && sourceFile != &g_effectFile)
        payload = FindTextureChunkById16(&g_effectFile, id16);
    if (!payload && g_sharedReady && sourceFile != &g_sharedFile)
        payload = FindTextureChunkById16(&g_sharedFile, id16);
    if (!payload) return NULL;

    tex = FindCachedTexture(payload + 1);
    if (tex) return tex;
    if (!GfxIsReady()) return NULL;
    if (!RegisterTextureChunk(payload)) return NULL;
    return FindCachedTexture(payload + 1);
}
