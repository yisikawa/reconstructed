#pragma once

#include "palladium.h"

// Direct3D 11 host: owns the device, swap chain, render target / depth views,
// the HUD text renderer (GDI DrawTextA -> DIB -> dynamic texture -> screen-space
// quad) and presents the EffectRenderer output.
BOOL InitD3D(HWND hwnd);
void CleanUpD3D(void);
void RenderFrame(void);

// HUD text renderer
bool HudInit(void);
void HudShutdown(void);
void HudDrawTextA(const char* text, const RECT* rect, UINT flags, DWORD color);
