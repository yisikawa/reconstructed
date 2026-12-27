#include "palladium.h"

LPDIRECT3D9         g_pD3D       = NULL;
LPDIRECT3DDEVICE9   g_pD3DDevice = NULL;
BOOL                g_bSetupOK   = FALSE;
BOOL                g_bD3DReady  = FALSE;
ID3DXFont*          g_pFont      = NULL;
D3DCAPS9            g_d3dCaps;
TexCacheEntry       g_texCache[MAX_TEXTURES];
int                 g_texCount   = 0;
IDirect3DTexture9*  g_pDefaultTexture = NULL;

// AltanaView DAT_0045d53c: 4x4 solid A8R8G8B8 (R=128, G=128, B=128, A=32)
// bound for groups with groupFlags & 0x100000 before the element draw.
static IDirect3DTexture9* CreateDefaultTexture()
{
    IDirect3DTexture9* pTex = NULL;
    if (!g_pD3DDevice) return NULL;
    if (FAILED(g_pD3DDevice->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8,
                                           D3DPOOL_MANAGED, &pTex, NULL)))
        return NULL;
    D3DLOCKED_RECT rc;
    if (SUCCEEDED(pTex->LockRect(0, &rc, NULL, 0))) {
        for (DWORD y = 0; y < 4; y++) {
            DWORD* row = (DWORD*)((BYTE*)rc.pBits + y * rc.Pitch);
            for (DWORD x = 0; x < 4; x++) row[x] = 0x20808080u;
        }
        pTex->UnlockRect(0);
    }
    return pTex;
}

// -----------------------------------------------------------------------------
// Direct3D 9 helpers (ported from old_src/ffxidx3d.cpp:
// CreatTex / InitD3D / CleanUpD3D)
// -----------------------------------------------------------------------------
IDirect3DTexture9* CreatTex(LPSTR dat, BYTE flags)
{
    IDirect3DTexture9* pTex = NULL;
    UINT xx = *(UINT*)(dat + 4);
    UINT yy = *(UINT*)(dat + 8);
    D3DLOCKED_RECT rc;
    HRESULT hr;

    // AltanaView FUN_00405b60: flag 0xA1 selects DXT1/DXT3; anything else
    // is an A8R8G8B8 palette texture.
    if (flags == 0xA1) {
        DWORD formatTag = *(DWORD*)(dat + 0x28);
        if (formatTag == 'DXT3') {
            hr = g_pD3DDevice->CreateTexture(xx, yy, 1, 0, D3DFMT_DXT3, D3DPOOL_MANAGED, &pTex, NULL);
            if (hr != D3D_OK) return NULL;
            hr = pTex->LockRect(0, &rc, NULL, 0);
            if (hr == D3D_OK) {
                CopyMemory(rc.pBits, dat + 0x28 + 12, (xx / 4) * (yy / 4) * 16);
                pTex->UnlockRect(0);
            }
            return pTex;
        }
        if (formatTag == 'DXT1') {
            hr = g_pD3DDevice->CreateTexture(xx, yy, 1, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &pTex, NULL);
            if (hr != D3D_OK) return NULL;
            hr = pTex->LockRect(0, &rc, NULL, 0);
            if (hr == D3D_OK) {
                CopyMemory(rc.pBits, dat + 0x28 + 12, (xx / 4) * (yy / 4) * 8);
                pTex->UnlockRect(0);
            }
            return pTex;
        }
        return NULL;
    }

    short bpp = *(short*)(dat + 0x0e);
    if (bpp != 8 && bpp != 4) return NULL;
    // Bit 5 of the chunk flags selects the palette base: 0xB1 places the
    // palette at dat+0x2C and indices at dat+0x42C, otherwise +0x28/+0x428.
    DWORD paletteOffset = 0x28 + ((flags & 0x20) ? 4 : 0);
    DWORD paletteBytes = (1u << bpp) * 4u;
    const DWORD* pal = (const DWORD*)(dat + paletteOffset);
    const BYTE* idx = (const BYTE*)(dat + paletteOffset + paletteBytes);

    hr = g_pD3DDevice->CreateTexture(xx, yy, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &pTex, NULL);
    if (hr != D3D_OK) return NULL;
    hr = pTex->LockRect(0, &rc, NULL, 0);
    if (hr == D3D_OK) {
        DWORD* pp = (DWORD*)rc.pBits;
        if (bpp == 8) {
            for (DWORD jy = 0; jy < yy; jy++) {
                for (DWORD jx = 0; jx < xx; jx++) {
                    pp[(yy - jy - 1) * xx + jx] = pal[idx[jy * xx + jx]];
                }
            }
        } else {
            DWORD pairs = xx >> 1;
            for (DWORD jy = 0; jy < yy; jy++) {
                const BYTE* row = idx + jy * pairs;
                for (DWORD jx = 0; jx < pairs; jx++) {
                    BYTE b = row[jx];
                    DWORD* dst = pp + (yy - jy - 1) * xx + jx * 2;
                    dst[0] = pal[b >> 4];
                    dst[1] = pal[b & 0x0f];
                }
            }
        }
        pTex->UnlockRect(0);
    }
    return pTex;
}

BOOL InitD3D(HWND hwnd)
{
    if (g_bSetupOK) return TRUE;
    if (g_pD3D) return FALSE;

    g_pD3D = Direct3DCreate9(D3D_SDK_VERSION);
    if (!g_pD3D) return FALSE;

    D3DDISPLAYMODE disp_mode;
    HRESULT hr = g_pD3D->GetAdapterDisplayMode(D3DADAPTER_DEFAULT, &disp_mode);
    if (FAILED(hr)) {
        g_pD3D->Release();
        g_pD3D = NULL;
        return FALSE;
    }

    D3DPRESENT_PARAMETERS pp;
    ZeroMemory(&pp, sizeof(pp));
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = disp_mode.Format;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D16;
    pp.BackBufferCount = 1;
    pp.hDeviceWindow = hwnd;

    hr = g_pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &g_pD3DDevice);
    if (FAILED(hr)) {
        hr = g_pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &g_pD3DDevice);
        if (FAILED(hr)) {
            hr = g_pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_REF, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &g_pD3DDevice);
            if (FAILED(hr)) {
                g_pD3D->Release();
                g_pD3D = NULL;
                return FALSE;
            }
        }
    }
    g_pD3DDevice->GetDeviceCaps(&g_d3dCaps);
    g_pDefaultTexture = CreateDefaultTexture();
    g_bSetupOK = TRUE;
    return TRUE;
}

void CleanUpD3D(void)
{
    if (!g_bSetupOK) return;
    if (g_pDefaultTexture) {
        g_pDefaultTexture->Release();
        g_pDefaultTexture = NULL;
    }
    if (g_pD3DDevice) {
        g_pD3DDevice->Release();
        g_pD3DDevice = NULL;
    }
    if (g_pD3D) {
        g_pD3D->Release();
        g_pD3D = NULL;
    }
    g_bSetupOK = FALSE;
}

// =============================================================================
// Texture cache / effect element classes
// =============================================================================
IDirect3DTexture9* FindCachedTexture(const void* id16)
{
    for (int i = 0; i < g_texCount; i++) {
        if (EqualId16NoCase(id16, g_texCache[i].id))
            return g_texCache[i].pTex;
    }
    return NULL;
}

// Resolve an ElementA/B/C texture by its 16-byte ID. AltanaView
// FUN_004059a0 looks the name up in the DAT context the element chunk came
// from and lazily creates the texture from that context's type 0x20 chunk.
// Palladium only pre-registers the current DAT's type 0x20 chunks, so shared
// DAT textures (e.g. Fire III hit7 -> "hit3    hit30   ") need this fallback.
IDirect3DTexture9* ResolveElementTexture(FFXIFile* sourceFile, const void* id16)
{
    if (!id16) return NULL;
    IDirect3DTexture9* tex = FindCachedTexture(id16);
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
    if (!g_pD3DDevice) return NULL;
    if (!RegisterTextureChunk(payload)) return NULL;
    return FindCachedTexture(payload + 1);
}

// register a DAT chunk of type 0x20 into the global texture cache.
// Parameter is the chunk payload (chunk + 0x10): IMGINFO { BYTE flg; char id[16]; ... }
BOOL RegisterTextureChunk(BYTE* payload)
{
    if (g_texCount >= MAX_TEXTURES) return FALSE;
    TexCacheEntry& e = g_texCache[g_texCount];
    memcpy(e.id, payload + 1, 16);
    e.used = 0;
    e.pTex = CreatTex((LPSTR)(payload + 0x11), payload[0]);
    if (!e.pTex) return FALSE;
    g_texCount++;
    return TRUE;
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
    if (g_pD3DDevice) {
        D3DMATRIX m;
        if (SUCCEEDED(g_pD3DDevice->GetTransform(D3DTS_VIEW, &m))) {
            memcpy(outView, &m, sizeof(D3DMATRIX));
            return true;
        }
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

// render one frame (HUD text + effect)
void RenderFrame(void)
{
    if (!g_bD3DReady) return;

    RECT rc;
    GetClientRect(g_hwndMain, &rc);
    rc.top += (rc.bottom - rc.top) / 3;
    RECT hud = { 0, 0, 320, 480 };

    BOOL haveEffect = (g_effectFile.pdat != NULL &&
                       g_effectFile.dwSize != 0 &&
                       g_pEffect != NULL);

    if (!haveEffect) {
        g_pD3DDevice->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1.0f, 0);
        g_pD3DDevice->BeginScene();
        if (g_pFont) {
            char msg[256];
            lstrcpyA(msg, "この番号のエフェクトはありません。");
            g_pFont->DrawTextA(NULL, msg, -1, &rc, DT_CENTER, 0xFFFFFFFF);
        }
        g_pD3DDevice->EndScene();
        g_pD3DDevice->Present(NULL, NULL, NULL, NULL);
        return;
    }

    D3DXMATRIX matView, matProj, matWorld;
    BuildAltanaCamera(&matView, &matProj);
    g_pD3DDevice->SetTransform(D3DTS_VIEW, &matView);
    g_pD3DDevice->SetTransform(D3DTS_PROJECTION, &matProj);

    D3DXMatrixIdentity(&matWorld);
    g_pD3DDevice->SetTransform(D3DTS_WORLD, &matWorld);

    g_pD3DDevice->LightEnable(0, FALSE);
    g_pD3DDevice->SetRenderState((D3DRENDERSTATETYPE)0x89, 0); // D3DRS_LIGHTING
    g_pD3DDevice->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    g_pD3DDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    g_pD3DDevice->SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD);
    g_pD3DDevice->SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, TRUE);

    g_pD3DDevice->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff2a172d, 1.0f, 0);
    g_pD3DDevice->BeginScene();
    DrawEffectFrame(g_pEffect);
    if (g_pFont) {
        g_pFont->DrawTextA(NULL, g_debugLog, -1, &hud, 0, 0xFFFFFF00);
    }
    g_pD3DDevice->EndScene();
    g_pD3DDevice->Present(NULL, NULL, NULL, NULL);
}
