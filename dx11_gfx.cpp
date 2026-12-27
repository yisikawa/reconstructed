#include "dx11_gfx.h"
#include "effect_renderer.h"

ID3D11Device*           g_pDevice    = NULL;
ID3D11DeviceContext*    g_pContext   = NULL;
IDXGISwapChain*         g_pSwapChain = NULL;
ID3D11RenderTargetView* g_pRTV       = NULL;
ID3D11DepthStencilView* g_pDSV       = NULL;
BOOL                    g_bSetupOK   = FALSE;
BOOL                    g_bD3DReady  = FALSE;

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

    ID3D11Texture2D* backBuffer = NULL;
    hr = g_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backBuffer);
    if (FAILED(hr) || !backBuffer) return FailInitD3D();
    hr = g_pDevice->CreateRenderTargetView(backBuffer, NULL, &g_pRTV);
    backBuffer->Release();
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

    ID3D11Texture2D* depthTex = NULL;
    hr = g_pDevice->CreateTexture2D(&depthDesc, NULL, &depthTex);
    if (FAILED(hr) || !depthTex) return FailInitD3D();
    hr = g_pDevice->CreateDepthStencilView(depthTex, NULL, &g_pDSV);
    depthTex->Release();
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

    g_bSetupOK = TRUE;
    return TRUE;
}

void CleanUpD3D(void)
{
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

// render one frame (effect; HUD text returns in Task 5)
void RenderFrame(void)
{
    if (!g_bD3DReady) return;

    BOOL haveEffect = (g_effectFile.pdat != NULL &&
                       g_effectFile.dwSize != 0 &&
                       g_pEffect != NULL);

    if (!haveEffect) {
        const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        g_pContext->ClearRenderTargetView(g_pRTV, clearColor);
        g_pContext->ClearDepthStencilView(g_pDSV, D3D11_CLEAR_DEPTH, 1.0f, 0);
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
    DrawEffectFrame(g_pEffect);
    g_pSwapChain->Present(0, 0);
}
