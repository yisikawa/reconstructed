#pragma once
#include "palladium.h"

// カーソルが指す (time,value) ペア列を newRatio で線形補間し、factor を掛けて返す。
// カーソルは次区間へ進む。newRatio は 0..1 にクランプ、cursor が NULL なら 0。
float EvalKeyframe(ChanWord* cursor, float oldRatio, float newRatio, float factor);
// 0..1 クランプ後 *255 した ARGB（A=上位バイト）
DWORD PackColorRGBA(float r, float g, float b, float a);
// 各成分 (a*b+127)/255
DWORD MulColor255(DWORD color, DWORD mul);
// 2パス目（AltanaView FUN_0040bf00）のパーティクル色:
// RGB = texColor[0..2]、A = 2 * texColor[3] * particleAlpha（0..1 にクランプ）。
DWORD PackOverrideColorRGBA(const float texColor[4], float particleAlpha);
// 2パス目の頂点色: RGB は overrideColor の RGB で置き換え、A は
// min(255, (vertexAlpha * overrideAlpha) >> 7)（AltanaView の /128 飽和乗算）。
DWORD ApplyOverrideColor(DWORD vertexColor, DWORD overrideColor);
// 2パス目の UV: (nx,ny,nz) を正規化し u = 2*nx*nz+0.5, v = 2*ny*nz+0.5。
void OverrideUvFromNormal(float nx, float ny, float nz, float* outU, float* outV);
// chunkOffset はチャンク先頭からの絶対オフセット。payloadCopy 内なら
// payloadCopy + (chunkOffset - 0x90)、範囲外なら NULL。
BYTE* RemapPayloadOffset(BYTE* payloadCopy, DWORD payloadSize, DWORD chunkOffset);
// *rec を 1 レコード進める。len<=0 や listEnd 超過なら false（*rec は変更しない）。
bool AdvanceRecord(const BYTE** rec, const BYTE* listStart, const BYTE* listEnd);

// タイムライン (type 7) レコード走査ヘルパ (設計 §5.9)。
// レコード: rec[0]=op, rec[1]=長さ(DWORD 単位), rec+4=u16 delta フレーム,
// rec+6=u16 arg, rec+8=ID。
BYTE* TimelineNext(BYTE* rec);                  // rec + (signed char)rec[1] * 4
BYTE* TimelineSkipToAfter(BYTE* rec, int op);   // op を持つレコードの次まで進む
BYTE* TimelineSkipToEnd(BYTE* rec);             // op==0 まで進む
