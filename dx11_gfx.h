#pragma once

#include "palladium.h"

// Direct3D 11 host: owns the device, swap chain, render target / depth views
// and presents the EffectRenderer output. HUD text is added in Task 5.
BOOL InitD3D(HWND hwnd);
void CleanUpD3D(void);
void RenderFrame(void);
