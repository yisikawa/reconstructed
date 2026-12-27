#include "dx11_gfx.h"
#include "effect_renderer.h"

ID3D11Device*           g_pDevice    = NULL;
ID3D11DeviceContext*    g_pContext   = NULL;
IDXGISwapChain*         g_pSwapChain = NULL;
ID3D11RenderTargetView* g_pRTV       = NULL;
ID3D11DepthStencilView* g_pDSV       = NULL;
BOOL                    g_bSetupOK   = FALSE;
BOOL                    g_bD3DReady  = FALSE;

// =============================================================================
// HUD text renderer
//
// Replaces ID3DXFont: text is laid out with GDI DrawTextA into a top-down
// 32-bit DIB, the white glyph coverage becomes the texture alpha channel of a
// dynamic B8G8R8A8 texture, and a screen-space triangle strip textured quad is
// drawn with a dedicated embedded-HLSL VS/PS. All pipeline state touched by
// the draw is saved and restored around it.
// =============================================================================
namespace {

struct HudVertex
{
    float x, y; // screen pixels, top-left origin
    float u, v;
};

struct HudConstants
{
    float color[4];     // RGBA (0..1)
    float screenSize[2]; // backbuffer width/height
    float pad[2];
};
static_assert(sizeof(HudConstants) == 32, "HudConstants must be 16-byte aligned");

static const char kHudVS[] =
    "cbuffer cbHud : register(b0)\n"
    "{\n"
    "    float4 color;\n"
    "    float2 screenSize;\n"
    "    float2 pad;\n"
    "};\n"
    "\n"
    "struct VSInput\n"
    "{\n"
    "    float2 pos : POSITION;\n"
    "    float2 uv  : TEXCOORD0;\n"
    "};\n"
    "\n"
    "struct VSOutput\n"
    "{\n"
    "    float4 pos : SV_POSITION;\n"
    "    float2 uv  : TEXCOORD0;\n"
    "};\n"
    "\n"
    "VSOutput VSMain(VSInput input)\n"
    "{\n"
    "    VSOutput output;\n"
    "    float2 ndc = float2(input.pos.x * 2.0 / screenSize.x - 1.0,\n"
    "                        1.0 - input.pos.y * 2.0 / screenSize.y);\n"
    "    output.pos = float4(ndc, 0.0, 1.0);\n"
    "    output.uv = input.uv;\n"
    "    return output;\n"
    "}\n";

static const char kHudPS[] =
    "cbuffer cbHud : register(b0)\n"
    "{\n"
    "    float4 color;\n"
    "    float2 screenSize;\n"
    "    float2 pad;\n"
    "};\n"
    "\n"
    "Texture2D tex : register(t0);\n"
    "SamplerState samp : register(s0);\n"
    "\n"
    "struct PSInput\n"
    "{\n"
    "    float4 pos : SV_POSITION;\n"
    "    float2 uv  : TEXCOORD0;\n"
    "};\n"
    "\n"
    "float4 PSMain(PSInput input) : SV_TARGET\n"
    "{\n"
    "    return tex.Sample(samp, input.uv) * color;\n"
    "}\n";

struct HudState
{
    bool initialized;
    HFONT hFont;
    HDC memDC;
    HBITMAP dib;
    HGDIOBJ oldBitmap;
    void* dibBits;
    int dibWidth;
    int dibHeight;
    int dibPitch;

    ID3D11VertexShader* vs;
    ID3D11PixelShader* ps;
    ID3D11InputLayout* inputLayout;
    ID3D11BlendState* blendState;
    ID3D11DepthStencilState* depthState;
    ID3D11RasterizerState* rasterState;
    ID3D11SamplerState* samplerState;
    ID3D11Buffer* vb;
    ID3D11Buffer* cb;
    ID3D11Texture2D* texture;
    ID3D11ShaderResourceView* srv;
    int texWidth;
    int texHeight;

    UINT screenWidth;
    UINT screenHeight;
};

static HudState g_hud;

template <typename T>
static void HudRelease(T*& p)
{
    if (p) { p->Release(); p = NULL; }
}

static ID3DBlob* CompileHudShader(const char* source, const char* entry, const char* target)
{
    ID3DBlob* blob = NULL;
    ID3DBlob* errors = NULL;
    HRESULT hr = D3DCompile(source, strlen(source), "hud.hlsl", NULL, NULL,
                            entry, target, 0, 0, &blob, &errors);
    if (FAILED(hr) || !blob) {
        if (errors && errors->GetBufferPointer() && errors->GetBufferSize() > 0) {
            char detail[512];
            SIZE_T n = errors->GetBufferSize();
            if (n >= sizeof(detail)) n = sizeof(detail) - 1;
            memcpy(detail, errors->GetBufferPointer(), (size_t)n);
            detail[n] = '\0';
            char msg[640];
            _snprintf(msg, sizeof(msg) - 1, "HUD: %s shader compile failed: %s", entry, detail);
            msg[sizeof(msg) - 1] = '\0';
            DebugPrintf("%s", msg);
        } else {
            DebugPrintf("HUD: %s shader compile failed (hr=%08lx)", entry, (unsigned long)hr);
        }
        if (errors) errors->Release();
        if (blob) blob->Release();
        return NULL;
    }
    if (errors) errors->Release();
    return blob;
}

// Create (or resize) the DIB + dynamic texture/srv to width x height.
static bool EnsureHudSurface(int width, int height)
{
    if (!g_hud.memDC || !g_pDevice) return false;
    if (g_hud.dib && g_hud.dibWidth == width && g_hud.dibHeight == height &&
        g_hud.texture && g_hud.srv &&
        g_hud.texWidth == width && g_hud.texHeight == height)
        return true;

    if (g_hud.dib) {
        if (g_hud.oldBitmap) SelectObject(g_hud.memDC, g_hud.oldBitmap);
        DeleteObject(g_hud.dib);
        g_hud.dib = NULL;
        g_hud.oldBitmap = NULL;
        g_hud.dibBits = NULL;
    }
    HudRelease(g_hud.srv);
    HudRelease(g_hud.texture);
    g_hud.dibWidth = g_hud.dibHeight = g_hud.dibPitch = 0;
    g_hud.texWidth = g_hud.texHeight = 0;

    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = NULL;
    HBITMAP dib = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        return false;
    }
    HGDIOBJ old = SelectObject(g_hud.memDC, dib);
    if (!old || old == HGDI_ERROR) {
        DeleteObject(dib);
        return false;
    }
    g_hud.dib = dib;
    g_hud.oldBitmap = old;
    g_hud.dibBits = bits;
    g_hud.dibWidth = width;
    g_hud.dibHeight = height;
    g_hud.dibPitch = width * 4; // 32bpp rows are DWORD aligned

    D3D11_TEXTURE2D_DESC td;
    ZeroMemory(&td, sizeof(td));
    td.Width = (UINT)width;
    td.Height = (UINT)height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.SampleDesc.Quality = 0;
    td.Usage = D3D11_USAGE_DYNAMIC;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(g_pDevice->CreateTexture2D(&td, NULL, &g_hud.texture)) || !g_hud.texture) {
        HudRelease(g_hud.texture);
        return false;
    }
    if (FAILED(g_pDevice->CreateShaderResourceView(g_hud.texture, NULL, &g_hud.srv)) || !g_hud.srv) {
        HudRelease(g_hud.srv);
        return false;
    }
    g_hud.texWidth = width;
    g_hud.texHeight = height;
    return true;
}

// Pipeline bindings captured before a HUD draw and restored afterwards.
struct HudSavedState
{
    ComPtr<ID3D11BlendState> blendState;
    FLOAT blendFactor[4];
    UINT sampleMask;
    ComPtr<ID3D11DepthStencilState> depthStencilState;
    UINT stencilRef;
    ComPtr<ID3D11RasterizerState> rasterizerState;
    UINT viewportCount;
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    ComPtr<ID3D11InputLayout> inputLayout;
    D3D11_PRIMITIVE_TOPOLOGY topology;
    ComPtr<ID3D11Buffer> vertexBuffer;
    UINT vertexStride;
    UINT vertexOffset;
    ComPtr<ID3D11VertexShader> vertexShader;
    ComPtr<ID3D11PixelShader> pixelShader;
    ComPtr<ID3D11Buffer> vsConstantBuffer;
    ComPtr<ID3D11Buffer> psConstantBuffer;
    ComPtr<ID3D11ShaderResourceView> psShaderResource;
    ComPtr<ID3D11SamplerState> psSampler;

    HudSavedState()
        : sampleMask(0), stencilRef(0), viewportCount(0),
          topology(D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED),
          vertexStride(0), vertexOffset(0)
    {
        ZeroMemory(blendFactor, sizeof(blendFactor));
        ZeroMemory(viewports, sizeof(viewports));
    }
};

static void SaveHudState(HudSavedState* s)
{
    if (!s) return;
    *s = HudSavedState();
    if (!g_pContext) return;
    g_pContext->OMGetBlendState(s->blendState.GetAddressOf(), s->blendFactor, &s->sampleMask);
    g_pContext->OMGetDepthStencilState(s->depthStencilState.GetAddressOf(), &s->stencilRef);
    g_pContext->RSGetState(s->rasterizerState.GetAddressOf());
    s->viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    g_pContext->RSGetViewports(&s->viewportCount, s->viewports);
    g_pContext->IAGetInputLayout(s->inputLayout.GetAddressOf());
    g_pContext->IAGetPrimitiveTopology(&s->topology);
    g_pContext->IAGetVertexBuffers(0, 1, s->vertexBuffer.GetAddressOf(),
                                   &s->vertexStride, &s->vertexOffset);
    g_pContext->VSGetShader(s->vertexShader.GetAddressOf(), NULL, NULL);
    g_pContext->PSGetShader(s->pixelShader.GetAddressOf(), NULL, NULL);
    g_pContext->VSGetConstantBuffers(0, 1, s->vsConstantBuffer.GetAddressOf());
    g_pContext->PSGetConstantBuffers(0, 1, s->psConstantBuffer.GetAddressOf());
    g_pContext->PSGetShaderResources(0, 1, s->psShaderResource.GetAddressOf());
    g_pContext->PSGetSamplers(0, 1, s->psSampler.GetAddressOf());
}

static void RestoreHudState(HudSavedState* s)
{
    if (!s) return;
    if (g_pContext) {
        g_pContext->OMSetBlendState(s->blendState.Get(), s->blendFactor, s->sampleMask);
        g_pContext->OMSetDepthStencilState(s->depthStencilState.Get(), s->stencilRef);
        g_pContext->RSSetState(s->rasterizerState.Get());
        g_pContext->RSSetViewports(s->viewportCount, s->viewports);
        g_pContext->IASetInputLayout(s->inputLayout.Get());
        g_pContext->IASetPrimitiveTopology(s->topology);
        g_pContext->IASetVertexBuffers(0, 1, s->vertexBuffer.GetAddressOf(),
                                       &s->vertexStride, &s->vertexOffset);
        g_pContext->VSSetShader(s->vertexShader.Get(), NULL, 0);
        g_pContext->PSSetShader(s->pixelShader.Get(), NULL, 0);
        g_pContext->VSSetConstantBuffers(0, 1, s->vsConstantBuffer.GetAddressOf());
        g_pContext->PSSetConstantBuffers(0, 1, s->psConstantBuffer.GetAddressOf());
        g_pContext->PSSetShaderResources(0, 1, s->psShaderResource.GetAddressOf());
        g_pContext->PSSetSamplers(0, 1, s->psSampler.GetAddressOf());
    }
    *s = HudSavedState();
}

static void DrawHudQuad(const RECT& dst, DWORD color)
{
    D3D11_MAPPED_SUBRESOURCE mapped;
    ZeroMemory(&mapped, sizeof(mapped));
    if (FAILED(g_pContext->Map(g_hud.vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || !mapped.pData)
        return;
    HudVertex* v = (HudVertex*)mapped.pData;
    v[0].x = (float)dst.left;  v[0].y = (float)dst.top;    v[0].u = 0.0f; v[0].v = 0.0f;
    v[1].x = (float)dst.right; v[1].y = (float)dst.top;    v[1].u = 1.0f; v[1].v = 0.0f;
    v[2].x = (float)dst.left;  v[2].y = (float)dst.bottom; v[2].u = 0.0f; v[2].v = 1.0f;
    v[3].x = (float)dst.right; v[3].y = (float)dst.bottom; v[3].u = 1.0f; v[3].v = 1.0f;
    g_pContext->Unmap(g_hud.vb, 0);

    ZeroMemory(&mapped, sizeof(mapped));
    if (FAILED(g_pContext->Map(g_hud.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || !mapped.pData)
        return;
    HudConstants* c = (HudConstants*)mapped.pData;
    c->color[0] = ((color >> 16) & 0xff) / 255.0f;
    c->color[1] = ((color >> 8) & 0xff) / 255.0f;
    c->color[2] = (color & 0xff) / 255.0f;
    c->color[3] = ((color >> 24) & 0xff) / 255.0f;
    c->screenSize[0] = (float)g_hud.screenWidth;
    c->screenSize[1] = (float)g_hud.screenHeight;
    c->pad[0] = 0.0f;
    c->pad[1] = 0.0f;
    g_pContext->Unmap(g_hud.cb, 0);

    static const FLOAT kBlendFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    UINT stride = (UINT)sizeof(HudVertex);
    UINT offset = 0;
    g_pContext->IASetInputLayout(g_hud.inputLayout);
    g_pContext->IASetVertexBuffers(0, 1, &g_hud.vb, &stride, &offset);
    g_pContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    g_pContext->VSSetShader(g_hud.vs, NULL, 0);
    g_pContext->PSSetShader(g_hud.ps, NULL, 0);
    g_pContext->VSSetConstantBuffers(0, 1, &g_hud.cb);
    g_pContext->PSSetConstantBuffers(0, 1, &g_hud.cb);
    g_pContext->PSSetShaderResources(0, 1, &g_hud.srv);
    g_pContext->PSSetSamplers(0, 1, &g_hud.samplerState);
    g_pContext->RSSetState(g_hud.rasterState);
    g_pContext->OMSetBlendState(g_hud.blendState, kBlendFactor, 0xffffffffu);
    g_pContext->OMSetDepthStencilState(g_hud.depthState, 0);
    g_pContext->Draw(4, 0);
}

} // namespace

bool HudInit(void)
{
    if (g_hud.initialized) return true;
    if (!g_pDevice || !g_pContext) return false;
    HudShutdown();

    LOGFONTA lf;
    ZeroMemory(&lf, sizeof(lf));
    lf.lfHeight = -12;
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    lf.lfQuality = DEFAULT_QUALITY;
    lf.lfPitchAndFamily = 0x30;
    // Arial has no Japanese glyphs: CP932 text rendered as mojibake when
    // verified visually, so the face is fixed to MS Gothic.
    lstrcpynA(lf.lfFaceName, "MS Gothic", LF_FACESIZE);
    g_hud.hFont = CreateFontIndirectA(&lf);
    g_hud.memDC = CreateCompatibleDC(NULL);
    if (!g_hud.hFont || !g_hud.memDC) {
        HudShutdown();
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd;
    ZeroMemory(&sd, sizeof(sd));
    if (!g_pSwapChain || FAILED(g_pSwapChain->GetDesc(&sd)) ||
        sd.BufferDesc.Width == 0 || sd.BufferDesc.Height == 0) {
        HudShutdown();
        return false;
    }
    g_hud.screenWidth = sd.BufferDesc.Width;
    g_hud.screenHeight = sd.BufferDesc.Height;

    ID3DBlob* vsBlob = CompileHudShader(kHudVS, "VSMain", "vs_4_0");
    ID3DBlob* psBlob = CompileHudShader(kHudPS, "PSMain", "ps_4_0");
    bool ok = (vsBlob != NULL && psBlob != NULL);
    if (ok) {
        static const D3D11_INPUT_ELEMENT_DESC kElements[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        ok = SUCCEEDED(g_pDevice->CreateVertexShader(vsBlob->GetBufferPointer(),
                                                     vsBlob->GetBufferSize(), NULL, &g_hud.vs)) &&
             SUCCEEDED(g_pDevice->CreatePixelShader(psBlob->GetBufferPointer(),
                                                    psBlob->GetBufferSize(), NULL, &g_hud.ps)) &&
             SUCCEEDED(g_pDevice->CreateInputLayout(kElements, 2,
                                                    vsBlob->GetBufferPointer(),
                                                    vsBlob->GetBufferSize(), &g_hud.inputLayout));
        if (!ok) DebugPrintf("HUD: failed to create shader objects / input layout");
    }
    if (vsBlob) vsBlob->Release();
    if (psBlob) psBlob->Release();
    if (!ok) {
        HudShutdown();
        return false;
    }

    D3D11_BLEND_DESC bd;
    ZeroMemory(&bd, sizeof(bd));
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(g_pDevice->CreateBlendState(&bd, &g_hud.blendState)) || !g_hud.blendState) {
        DebugPrintf("HUD: failed to create blend state");
        HudShutdown();
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dd;
    ZeroMemory(&dd, sizeof(dd));
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    dd.StencilEnable = FALSE;
    dd.StencilReadMask = D3D11_DEFAULT_STENCIL_READ_MASK;
    dd.StencilWriteMask = D3D11_DEFAULT_STENCIL_WRITE_MASK;
    dd.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
    dd.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
    dd.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
    dd.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
    dd.BackFace = dd.FrontFace;
    if (FAILED(g_pDevice->CreateDepthStencilState(&dd, &g_hud.depthState)) || !g_hud.depthState) {
        DebugPrintf("HUD: failed to create depth stencil state");
        HudShutdown();
        return false;
    }

    D3D11_RASTERIZER_DESC rd;
    ZeroMemory(&rd, sizeof(rd));
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.FrontCounterClockwise = FALSE;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = FALSE;
    rd.MultisampleEnable = FALSE;
    rd.AntialiasedLineEnable = FALSE;
    if (FAILED(g_pDevice->CreateRasterizerState(&rd, &g_hud.rasterState)) || !g_hud.rasterState) {
        DebugPrintf("HUD: failed to create rasterizer state");
        HudShutdown();
        return false;
    }

    D3D11_SAMPLER_DESC sm;
    ZeroMemory(&sm, sizeof(sm));
    sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.MaxAnisotropy = 1;
    sm.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sm.MinLOD = 0.0f;
    sm.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(g_pDevice->CreateSamplerState(&sm, &g_hud.samplerState)) || !g_hud.samplerState) {
        DebugPrintf("HUD: failed to create sampler state");
        HudShutdown();
        return false;
    }

    D3D11_BUFFER_DESC vb;
    ZeroMemory(&vb, sizeof(vb));
    vb.ByteWidth = (UINT)(sizeof(HudVertex) * 4);
    vb.Usage = D3D11_USAGE_DYNAMIC;
    vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(g_pDevice->CreateBuffer(&vb, NULL, &g_hud.vb)) || !g_hud.vb) {
        DebugPrintf("HUD: failed to create vertex buffer");
        HudShutdown();
        return false;
    }

    D3D11_BUFFER_DESC cb;
    ZeroMemory(&cb, sizeof(cb));
    cb.ByteWidth = (UINT)sizeof(HudConstants);
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(g_pDevice->CreateBuffer(&cb, NULL, &g_hud.cb)) || !g_hud.cb) {
        DebugPrintf("HUD: failed to create constant buffer");
        HudShutdown();
        return false;
    }

    g_hud.initialized = true;
    return true;
}

void HudShutdown(void)
{
    if (g_hud.memDC && g_hud.dib) {
        if (g_hud.oldBitmap) SelectObject(g_hud.memDC, g_hud.oldBitmap);
        DeleteObject(g_hud.dib);
    }
    g_hud.dib = NULL;
    g_hud.oldBitmap = NULL;
    g_hud.dibBits = NULL;
    g_hud.dibWidth = g_hud.dibHeight = g_hud.dibPitch = 0;
    if (g_hud.memDC) {
        DeleteDC(g_hud.memDC);
        g_hud.memDC = NULL;
    }
    if (g_hud.hFont) {
        DeleteObject(g_hud.hFont);
        g_hud.hFont = NULL;
    }

    HudRelease(g_hud.srv);
    HudRelease(g_hud.texture);
    HudRelease(g_hud.vb);
    HudRelease(g_hud.cb);
    HudRelease(g_hud.inputLayout);
    HudRelease(g_hud.blendState);
    HudRelease(g_hud.depthState);
    HudRelease(g_hud.rasterState);
    HudRelease(g_hud.samplerState);
    HudRelease(g_hud.ps);
    HudRelease(g_hud.vs);

    g_hud.texWidth = g_hud.texHeight = 0;
    g_hud.screenWidth = g_hud.screenHeight = 0;
    g_hud.initialized = false;
}

void HudDrawTextA(const char* text, const RECT* rect, UINT flags, DWORD color)
{
    if (!g_hud.initialized || !g_pContext || !g_pDevice) return;
    if (!text || text[0] == '\0' || !rect || !g_hwndMain) return;

    RECT client;
    if (!GetClientRect(g_hwndMain, &client)) return;
    int clipR = client.right < (int)g_hud.screenWidth ? client.right : (int)g_hud.screenWidth;
    int clipB = client.bottom < (int)g_hud.screenHeight ? client.bottom : (int)g_hud.screenHeight;
    if (clipR <= 0 || clipB <= 0) return;

    // Visible portion of the requested rect (client / backbuffer clipped).
    RECT dst = *rect;
    if (dst.left < 0) dst.left = 0;
    if (dst.top < 0) dst.top = 0;
    if (dst.right > clipR) dst.right = clipR;
    if (dst.bottom > clipB) dst.bottom = clipB;
    int width = dst.right - dst.left;
    int height = dst.bottom - dst.top;
    if (width <= 0 || height <= 0) return;

    if (!EnsureHudSurface(width, height)) return;

    // 1. GDI text layout. The rect is shifted by the clipped origin so the
    //    DIB starts at dst, while the full rect dimensions still drive
    //    centering and clipping (GDI clips at the DIB bounds).
    ZeroMemory(g_hud.dibBits, (size_t)g_hud.dibPitch * (size_t)height);
    HGDIOBJ oldFont = SelectObject(g_hud.memDC, g_hud.hFont);
    int oldBkMode = SetBkMode(g_hud.memDC, TRANSPARENT);
    COLORREF oldTextColor = SetTextColor(g_hud.memDC, RGB(255, 255, 255));
    RECT tr;
    tr.left   = rect->left - dst.left;
    tr.top    = rect->top - dst.top;
    tr.right  = rect->right - dst.left;
    tr.bottom = rect->bottom - dst.top;
    DrawTextA(g_hud.memDC, text, -1, &tr, flags);
    SetTextColor(g_hud.memDC, oldTextColor);
    SetBkMode(g_hud.memDC, oldBkMode);
    if (oldFont) SelectObject(g_hud.memDC, oldFont);

    // 2. White glyph coverage -> opaque white texture with coverage as alpha.
    BYTE* p = (BYTE*)g_hud.dibBits;
    int pixels = width * height;
    for (int i = 0; i < pixels; i++, p += 4) {
        BYTE b = p[0], g = p[1], r = p[2];
        BYTE a = b > g ? b : g;
        if (r > a) a = r;
        p[0] = 255;
        p[1] = 255;
        p[2] = 255;
        p[3] = a;
    }

    // 3. Upload the DIB into the dynamic texture.
    D3D11_MAPPED_SUBRESOURCE mapped;
    ZeroMemory(&mapped, sizeof(mapped));
    if (FAILED(g_pContext->Map(g_hud.texture, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || !mapped.pData)
        return;
    for (int y = 0; y < height; y++) {
        memcpy((BYTE*)mapped.pData + (size_t)y * mapped.RowPitch,
               (const BYTE*)g_hud.dibBits + (size_t)y * (size_t)g_hud.dibPitch,
               (size_t)width * 4);
    }
    g_pContext->Unmap(g_hud.texture, 0);

    // 4. Draw the screen-space quad, preserving all touched pipeline state.
    HudSavedState saved;
    SaveHudState(&saved);
    DrawHudQuad(dst, color);
    RestoreHudState(&saved);
}

// -----------------------------------------------------------------------------
// Direct3D 11 host (replaces the Direct3D 9 host from d3d_gfx.cpp:
// InitD3D / CleanUpD3D / RenderFrame)
// -----------------------------------------------------------------------------
static void ReleaseHostObjects(void)
{
    if (g_pRTV)       { g_pRTV->Release();       g_pRTV = NULL; }
    if (g_pDSV)       { g_pDSV->Release();       g_pDSV = NULL; }
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = NULL; }
    if (g_pContext)   { g_pContext->Release();   g_pContext = NULL; }
    if (g_pDevice)    { g_pDevice->Release();    g_pDevice = NULL; }
}

static BOOL FailInitD3D(void)
{
    HudShutdown();
    if (g_pEffectRenderer) {
        g_pEffectRenderer->Shutdown();
        delete g_pEffectRenderer;
        g_pEffectRenderer = NULL;
    }
    ReleaseHostObjects();
    MessageBoxA(NULL, "Direct3D11の初期化に失敗・・(- -)", "error", MB_OK | MB_ICONEXCLAMATION);
    return FALSE;
}

BOOL InitD3D(HWND hwnd)
{
    if (g_bSetupOK) return TRUE;
    if (g_pDevice) return FALSE;

    RECT rc;
    if (!GetClientRect(hwnd, &rc)) return FailInitD3D();
    UINT width = (UINT)(rc.right - rc.left);
    UINT height = (UINT)(rc.bottom - rc.top);
    if (width == 0 || height == 0) return FailInitD3D();

    DXGI_SWAP_CHAIN_DESC sd;
    ZeroMemory(&sd, sizeof(sd));
    sd.BufferCount = 1;
    sd.BufferDesc.Width = width;
    sd.BufferDesc.Height = height;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 0;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    sd.Flags = 0;

    D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
    D3D_DRIVER_TYPE driverTypes[] = {
        D3D_DRIVER_TYPE_HARDWARE,
        D3D_DRIVER_TYPE_WARP
    };

    HRESULT hr = E_FAIL;
    for (int i = 0; i < 2; i++) {
        hr = D3D11CreateDeviceAndSwapChain(
            NULL, driverTypes[i], NULL, 0,
            featureLevels, (UINT)(sizeof(featureLevels) / sizeof(featureLevels[0])),
            D3D11_SDK_VERSION, &sd,
            &g_pSwapChain, &g_pDevice, NULL, &g_pContext);
        if (SUCCEEDED(hr) && g_pSwapChain && g_pDevice && g_pContext)
            break;
        if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = NULL; }
        if (g_pContext)   { g_pContext->Release();   g_pContext = NULL; }
        if (g_pDevice)    { g_pDevice->Release();    g_pDevice = NULL; }
        hr = E_FAIL;
    }
    if (FAILED(hr) || !g_pSwapChain || !g_pDevice || !g_pContext)
        return FailInitD3D();

    ComPtr<ID3D11Texture2D> backBuffer;
    hr = g_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                 (void**)backBuffer.GetAddressOf());
    if (FAILED(hr) || !backBuffer) return FailInitD3D();
    hr = g_pDevice->CreateRenderTargetView(backBuffer.Get(), NULL, &g_pRTV);
    if (FAILED(hr) || !g_pRTV) return FailInitD3D();

    D3D11_TEXTURE2D_DESC depthDesc;
    ZeroMemory(&depthDesc, sizeof(depthDesc));
    depthDesc.Width = width;
    depthDesc.Height = height;
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.SampleDesc.Quality = 0;
    depthDesc.Usage = D3D11_USAGE_DEFAULT;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

    ComPtr<ID3D11Texture2D> depthTex;
    hr = g_pDevice->CreateTexture2D(&depthDesc, NULL, depthTex.GetAddressOf());
    if (FAILED(hr) || !depthTex) return FailInitD3D();
    hr = g_pDevice->CreateDepthStencilView(depthTex.Get(), NULL, &g_pDSV);
    if (FAILED(hr) || !g_pDSV) return FailInitD3D();

    g_pContext->OMSetRenderTargets(1, &g_pRTV, g_pDSV);
    D3D11_VIEWPORT vp;
    ZeroMemory(&vp, sizeof(vp));
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = (FLOAT)width;
    vp.Height = (FLOAT)height;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    g_pContext->RSSetViewports(1, &vp);

    g_pEffectRenderer = new EffectRenderer();
    if (!g_pEffectRenderer->Initialize(g_pDevice, g_pContext))
        return FailInitD3D();

    // HUD text is optional: if it fails to initialize, drawing is skipped.
    if (!HudInit())
        DebugPrintf("HUD text renderer initialization failed\r\n");

    g_bSetupOK = TRUE;
    return TRUE;
}

void CleanUpD3D(void)
{
    HudShutdown();
    if (g_pEffectRenderer) {
        g_pEffectRenderer->Shutdown();
        delete g_pEffectRenderer;
        g_pEffectRenderer = NULL;
    }
    if (g_pContext) g_pContext->ClearState();
    ReleaseHostObjects();
    g_bSetupOK = FALSE;
    g_bD3DReady = FALSE;
}

// render one frame (effect + HUD text)
void RenderFrame(void)
{
    if (!g_bD3DReady) return;

    RECT rc = { 0, 0, 0, 0 };
    if (g_hwndMain) GetClientRect(g_hwndMain, &rc);
    rc.top += (rc.bottom - rc.top) / 3;
    RECT hud = { 0, 0, 320, 480 };

    BOOL haveEffect = (g_effectFile.pdat != NULL &&
                       g_effectFile.dwSize != 0 &&
                       g_pEffect.get() != NULL);

    if (!haveEffect) {
        const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        g_pContext->ClearRenderTargetView(g_pRTV, clearColor);
        g_pContext->ClearDepthStencilView(g_pDSV, D3D11_CLEAR_DEPTH, 1.0f, 0);
        HudDrawTextA("この番号のエフェクトはありません。", &rc, DT_CENTER, 0xFFFFFFFF);
        g_pSwapChain->Present(0, 0);
        return;
    }

    D3DXMATRIX matView, matProj;
    BuildAltanaCamera(&matView, &matProj);
    GfxSetViewProj(&matView, &matProj);

    const float clearColor[4] = {
        0x2a / 255.0f, 0x17 / 255.0f, 0x2d / 255.0f, 1.0f
    };
    g_pContext->ClearRenderTargetView(g_pRTV, clearColor);
    g_pContext->ClearDepthStencilView(g_pDSV, D3D11_CLEAR_DEPTH, 1.0f, 0);
    DrawEffectFrame(g_pEffect.get());
    HudDrawTextA(g_debugLog, &hud, 0, 0xFFFFFF00);
    g_pSwapChain->Present(0, 0);
}
