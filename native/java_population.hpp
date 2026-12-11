#pragma once

#include <jni.h>

namespace pzre {
bool bindNativePopulation(JNIEnv* env) noexcept;
bool waitingForNativePopulationWorldName() noexcept;
bool fiveAcPopulationTileMayBeVisible(const unsigned char* image, void* context, int x, int y, int z) noexcept;
}
