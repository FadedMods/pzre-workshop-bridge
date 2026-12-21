#pragma once
#include "runtime.hpp"

namespace pzre {
// Native Item_Def gained 16 bytes in 1b6561cfb. Resolve only after layout selection.
inline size_t nativeItemDefinitionStride() noexcept
{
    return b1Layout() ? 0xe0 : 0xd0;
}

inline size_t nativeItemStateStride() noexcept
{
    return b1Layout() ? 0xac : 0xa8;
}
}
