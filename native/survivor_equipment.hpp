#pragma once

#include "runtime.hpp"
#include <jni.h>

namespace pzre {
struct NativeEquipmentDefinition {
    const unsigned char* record;
    uint16_t index;
};

struct NativeEquipmentItem {
    NativeEquipmentDefinition definition;
    unsigned char* state;
    uint32_t owner;
};

std::optional<NativeEquipmentDefinition> nativeEquipmentDefinition(uint64_t world, std::string_view fullType) noexcept;
std::optional<NativeEquipmentItem> nativeEquipmentItem(uint64_t world, uint32_t item, bool writable) noexcept;
std::string nativeEquipmentType(uint64_t world, uint16_t index);
void notifyNativeEquipmentChanged(uint64_t world, uint32_t item) noexcept;
bool nativeItemEquipped(const unsigned char* image, void* context, uint32_t item, bool localOnly = false) noexcept;
int nativeItemAttachedSlot(const unsigned char* image, void* context, uint32_t item,
    std::optional<uint32_t> knownOwner = std::nullopt) noexcept;
std::string_view nativeItemAttachmentText(const unsigned char* image, void* context, uint32_t item,
    int attachedSlot, bool model) noexcept;
enum class PlayerEquipment { Primary, Secondary, Worn, RemoveWorn };
std::array<uint32_t, 23> nativePlayerWornItems(const unsigned char* image) noexcept;
bool setNativePlayerEquipment(const unsigned char* image, void* context, uint32_t item, PlayerEquipment slot) noexcept;
bool queueNativeHotbarEquipment(const unsigned char* image, void* context, uint32_t item,
    bool primary, bool twoHands) noexcept;
bool changeNativePlayerAttachment(const unsigned char* image, void* context, uint32_t item,
    std::string_view location, bool remove) noexcept;
uint32_t nativePlayerAttachment(const unsigned char* image, void* context, std::string_view location) noexcept;
std::array<uint32_t, 10> nativePlayerAttachments(const unsigned char* image, void* context) noexcept;
uint32_t ensureSurvivorInventory(const unsigned char* image, unsigned char* body, void* context) noexcept;
bool suspendSurvivorEquipment(const unsigned char* image, unsigned char* body, void* context) noexcept;
std::string captureSurvivorEquipment(const unsigned char* image, const unsigned char* body);
bool restoreSurvivorEquipment(const unsigned char* image, unsigned char* body, void* context,
    std::string_view payload) noexcept;
bool bindSurvivorEquipment(JNIEnv* env, const ItemModules& modules) noexcept;
}
