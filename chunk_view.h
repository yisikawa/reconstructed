#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Bounds-checked view over a DAT chunk (starting at its 16-byte header).
struct ChunkView
{
    const unsigned char* data;
    size_t size;

    bool IsValid() const { return data != NULL && size >= 16; }
};

inline bool ChunkInRange(const ChunkView& view, size_t offset, size_t bytes)
{
    return view.data != NULL && offset <= view.size && bytes <= view.size - offset;
}

template <typename T>
inline bool ChunkRead(const ChunkView& view, size_t offset, T* out)
{
    if (!out || !ChunkInRange(view, offset, sizeof(T))) return false;
    memcpy(out, view.data + offset, sizeof(T));
    return true;
}

inline bool ChunkReadBytes(const ChunkView& view, size_t offset, void* out, size_t bytes)
{
    if (!out || !ChunkInRange(view, offset, bytes)) return false;
    memcpy(out, view.data + offset, bytes);
    return true;
}

inline bool ChunkSlice(const ChunkView& view, size_t offset, size_t bytes,
                       const unsigned char** out)
{
    if (!out || !ChunkInRange(view, offset, bytes)) return false;
    *out = view.data + offset;
    return true;
}

inline bool ChunkSlice(const ChunkView& view, size_t offset, size_t bytes,
                       ChunkView* out)
{
    if (!out || !ChunkInRange(view, offset, bytes)) return false;
    out->data = view.data + offset;
    out->size = bytes;
    return true;
}

inline bool ChunkIsType(const ChunkView& view, int type)
{
    DWORD flags = 0;
    if (!ChunkRead(view, 4, &flags)) return false;
    return (int)(flags & 0x7f) == type;
}

inline DWORD ChunkFlags(const ChunkView& view)
{
    DWORD flags = 0;
    if (!ChunkRead(view, 4, &flags)) return 0;
    return flags;
}
