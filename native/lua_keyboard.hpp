#pragma once
#include <array>
#include <mutex>
#include <string>

struct lua_State;

namespace pzre {
class LuaKeyboard {
public:
    enum class Event { Pressed, Held, Released };
    ~LuaKeyboard();
    void expose(lua_State* l);
    bool poll();
    bool changed(int key, Event event) const noexcept;
    bool textInputActive() const noexcept { return watchingText; }
    void setTextInputActive(bool enabled);
    std::string takeTextInput();
    static constexpr int limit = 256;

private:
    std::array<int, limit> scans{};
    std::array<bool, limit> current{};
    std::array<bool, limit> previous{};
    bool focused = false;
    bool watchingText = false;
    bool startedText = false;
    std::mutex textMutex;
    std::string pendingText;

    static int keyDown(lua_State* l);
    static int textEvent(void* context, void* event) noexcept;
    template <int Left, int Right> static int modifierDown(lua_State* l);
};
}
