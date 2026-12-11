#pragma once

#include <cstdint>
#include <jni.h>
#include <string>
#include <string_view>
#include <variant>

struct lua_State;

namespace pzre {
using AnimationValue = std::variant<std::monostate, bool, float, std::string>;
inline constexpr std::string_view localAnimationModData = "bridge:ef4:player-animation-variables";

std::string animationVariableKey(std::string_view key);
AnimationValue readAnimationVariable(uint64_t world, int64_t id, std::string_view key);
bool writeAnimationVariable(uint64_t world, int64_t id, std::string_view key, const AnimationValue& value);
AnimationValue readLocalAnimationVariable(uint64_t world, std::string_view key, void* context);
bool writeLocalAnimationVariable(uint64_t world, std::string_view key, const AnimationValue& value, void* context);
std::string_view readPlayerAnimationAction(uint64_t world, void* context = nullptr) noexcept;
bool reportActorAnimationEvent(uint64_t world, int64_t id, std::string_view event);
bool reportLocalAnimationEvent(uint64_t world, std::string_view event, void* context);
void captureLocalAnimationEvents(bool active) noexcept;
void pushLocalAnimationEvents(lua_State* state);
bool setPreviewAnimationState(unsigned char* animator, std::string_view state, void* context);
bool setPreviewAnimationVariable(uint64_t world, unsigned char* animator, std::string_view key,
    const AnimationValue& value, void* context);
void forgetPreviewAnimationVariables(const unsigned char* animator) noexcept;
void pushExtendedAnimationVariables(lua_State* state, const unsigned char* body);
void restoreExtendedAnimationVariables(lua_State* state, int table, const unsigned char* body, void* context);
void forgetAnimationVariables(uint64_t world, int64_t id, const unsigned char* body = nullptr) noexcept;
void clearAnimationVariables() noexcept;
bool bindAnimationVariables(JNIEnv* env) noexcept;
}
