#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pzre {
struct MenuEntry {
    std::wstring label;
    bool enabled = true;
    int action = -1;
    std::vector<MenuEntry> children;
};

std::wstring menuLabel(std::string_view text);

// Right-click opens the menu produced by build. choose receives the selected action.
// dismiss runs when the menu closes without a selection. All three run on the game thread.
void serviceModMenu(const std::function<std::vector<MenuEntry>()>& build,
    const std::function<void(int)>& choose, const std::function<void()>& dismiss);
void showModNotice();
void showModResult(const std::wstring& text);

struct ModPanel {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    std::wstring title;
};

void showModPanels(const std::vector<ModPanel>& panels);
void showBridgeHotbar(const std::vector<std::wstring>& slots);
int takeBridgeHotbarClick();

struct ModHit {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool modal = false;

    bool operator==(const ModHit& other) const
    {
        return x == other.x && y == other.y && width == other.width && height == other.height && modal == other.modal;
    }
};

struct ModSector {
    float innerRadius = 0.f;
    float startAngle = 0.f;
    float sweepAngle = 0.f;

    bool operator==(const ModSector& other) const
    {
        return innerRadius == other.innerRadius && startAngle == other.startAngle && sweepAngle == other.sweepAngle;
    }
};

struct ModDraw {
    std::string kind;
    std::string text;
    std::string align;
    std::wstring path;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    float r = 1.f;
    float g = 1.f;
    float b = 1.f;
    float a = 1.f;
    std::optional<ModHit> clip;
    std::optional<ModHit> atlasSource;
    ModSector sector;
    std::wstring atlasFile;
    bool linearSampling = false;
    bool tiled = false;
    bool replacesNativeUi = false;

    bool operator==(const ModDraw& other) const
    {
        return kind == other.kind && x == other.x && y == other.y && w == other.w && h == other.h &&
            r == other.r && g == other.g && b == other.b && a == other.a && clip == other.clip &&
            text == other.text && align == other.align && path == other.path && atlasSource == other.atlasSource &&
            sector == other.sector && atlasFile == other.atlasFile && linearSampling == other.linearSampling &&
            tiled == other.tiled && replacesNativeUi == other.replacesNativeUi;
    }
};

enum class ModPointer { None, Down, Up, Move, RightDown, RightUp, Wheel, Leave, Cancel, DoubleClick, WorldRightClick };
struct SpeechLayout {
    std::vector<std::string> lines;
    int width = 0;
    int lineHeight = 0;
};
SpeechLayout layoutModSpeech(std::string_view text);

struct ModInput {
    ModPointer kind = ModPointer::None;
    int x = 0;
    int y = 0;
    int wheel = 0;
};

bool showModDraw(int x, int y, int width, int height, const std::vector<ModDraw>& commands,
                     const std::vector<ModHit>& hits, bool* replacementVisible = nullptr);
void pumpModWindow();
ModInput takeModInput();
}

struct JNIEnv_;
using JNIEnv = JNIEnv_;
namespace pzre {
bool bindViewpointOverlay(JNIEnv* env);
bool copyViewpointFrame(std::vector<uint8_t>& outRgba, int& outWidth, int& outHeight, uint64_t& outGen,
    bool& outOpaque3d) noexcept;
void setViewpointVulkanPresented(bool active) noexcept;
}
