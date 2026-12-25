#pragma once
#include "palladium.h"

// カーソルが指す (time,value) ペア列を newRatio で線形補間し、factor を掛けて返す。
// カーソルは次区間へ進む。newRatio は 0..1 にクランプ、cursor が NULL なら 0。
float EvalKeyframe(ChanWord* cursor, float oldRatio, float newRatio, float factor);
// 0..1 クランプ後 *255 した ARGB（A=上位バイト）
DWORD PackColorRGBA(float r, float g, float b, float a);
// 各成分 (a*b+127)/255
DWORD MulColor255(DWORD color, DWORD mul);
// chunkOffset はチャンク先頭からの絶対オフセット。payloadCopy 内なら
// payloadCopy + (chunkOffset - 0x90)、範囲外なら NULL。
BYTE* RemapPayloadOffset(BYTE* payloadCopy, DWORD payloadSize, DWORD chunkOffset);
// *rec を 1 レコード進める。len<=0 や listEnd 超過なら false（*rec は変更しない）。
bool AdvanceRecord(const BYTE** rec, const BYTE* listStart, const BYTE* listEnd);
