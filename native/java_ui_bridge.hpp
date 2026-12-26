#pragma once

#include "context_menu.hpp"
#include <jni.h>
#include <vector>

namespace pzre {

// Registers native UI methods on zombie.ui.UIManager and zombie.ui.TextManager
// so Java mods render directly into the unified Vulkan replacement UI surface.
bool bindJavaUiBridge(JavaVM* vm, JNIEnv* env);

// Syncs live pointer/modal/replacement state into Java UIManager, invokes
// UIManager.update() and UIManager.render() for registered Java UI elements,
// and appends all emitted Java draw commands and hit rects into outDraws/outHits.
void collectJavaUiFrame(int mouseX, int mouseY, bool modalVisible, bool replacementActive,
    std::vector<ModDraw>& outDraws, std::vector<ModHit>& outHits) noexcept;

// Clears any queued Java UI draws (e.g. on world teardown).
void clearJavaUiFrame() noexcept;

} // namespace pzre
