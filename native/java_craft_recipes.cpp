#include "java_craft_recipes.hpp"
#include "actor_status.hpp"
#include "craft_outcomes.hpp"
#include "craft_recipes.hpp"
#include "fish_school.hpp"
#include "java_lua.hpp"
#include "java_thread.hpp"
#include "java_values.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "survivor_state.hpp"
#include <windows.h>
#include <array>
#include <atomic>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace pzre {
namespace {
constexpr uintptr_t fiveAcEvolvedRecipes = 0xc02478;
constexpr uintptr_t fiveAcPrepareEvolved = 0x48c630;
constexpr uintptr_t fiveAcApplyEvolved = 0x48fb10;
constexpr uintptr_t fiveAcAwardSkillXp = 0x14e310;
constexpr size_t evolvedRecipeStride = 0x40;
constexpr unsigned char evolvedActionKind = 51;
constexpr unsigned cookingSkill = 0xf;
using ApplyEvolved = uint32_t (*)(unsigned char*, uint32_t, uint32_t, int64_t, void*);
std::atomic<JavaVM*> evolvedVm{nullptr};

struct EvolvedOperation {
    JNIEnv* env;
    uint64_t world;
    std::string_view name;
    ApplyEvolved apply;
    unsigned char* actor;
    uint32_t base;
    uint32_t ingredient;
    int64_t recipe;
    void* context;
    bool started = false;
    uint32_t result = 0;
};

thread_local EvolvedOperation* activeEvolved = nullptr;

void dispatchEvolved(void* value)
{
    auto& operation = *static_cast<EvolvedOperation*>(value);
    auto* env = operation.env;
    const JavaLocals locals(env);
    if (!locals.ok)
        return;
    const auto type = env->FindClass("zombie/scripting/objects/EvolvedRecipe");
    if (!type)
        return;
    const auto method = env->GetStaticMethodID(type, "dispatchNativeAdd", "(JLjava/lang/String;II)V");
    if (!method)
        return;
    const auto name = javaString(env, operation.name);
    if (name)
        env->CallStaticVoidMethod(type, method, static_cast<jlong>(operation.world), name,
            static_cast<jint>(operation.base), static_cast<jint>(operation.ingredient));
}

struct EvolvedRecipeTable {
    const unsigned char* rows;
    int64_t size;

    std::string_view name(size_t index) const noexcept
    {
        struct NativeString { const char* data; int64_t length; } string{};
        std::memcpy(&string, rows + index * evolvedRecipeStride, sizeof string);
        if (string.length <= 0 || string.length > 256 || !readable(string.data, static_cast<size_t>(string.length)))
            return {};
        return {string.data, static_cast<size_t>(string.length)};
    }
};

std::optional<EvolvedRecipeTable> evolvedRecipes(const unsigned char* image) noexcept
{
    if (!image || !fiveAcLayout() || !readable(image + fiveAcEvolvedRecipes, sizeof(EvolvedRecipeTable)))
        return std::nullopt;
    EvolvedRecipeTable table{};
    std::memcpy(&table, image + fiveAcEvolvedRecipes, sizeof table);
    if (table.size <= 0 || table.size > std::numeric_limits<uint16_t>::max() ||
        !readable(table.rows, static_cast<size_t>(table.size) * evolvedRecipeStride))
        return std::nullopt;
    return table;
}

std::optional<uint16_t> evolvedRecipeIndex(const EvolvedRecipeTable& table, std::string_view name) noexcept
{
    if (name.substr(0, 5) == "Base.") name.remove_prefix(5);
    if (name.empty()) return std::nullopt;
    for (size_t i = 0; i < static_cast<size_t>(table.size); ++i)
        if (table.name(i) == name)
            return static_cast<uint16_t>(i);
    return std::nullopt;
}

jboolean JNICALL canReach(JNIEnv*, jclass, jlong world, jint fromX, jint fromY, jint toX, jint toY, jint z) noexcept
{
    return NativeCraftActionFrame::canReach(static_cast<uint64_t>(world), fromX, fromY, toX, toY, z);
}

void reportFailure(JNIEnv* env, const char* message)
{
    if (!env->ExceptionCheck()) {
        const auto type = env->FindClass("java/lang/IllegalStateException");
        if (type) {
            env->ThrowNew(type, message);
            env->DeleteLocalRef(type);
        }
    }
}

jbyteArray bytes(JNIEnv* env, std::string_view value)
{
    if (value.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()))
        throw std::runtime_error("Craft recipe text exceeds the Java array limit");
    const auto size = static_cast<jsize>(value.size());
    auto result = env->NewByteArray(size);
    if (result && size)
        env->SetByteArrayRegion(result, 0, size, reinterpret_cast<const jbyte*>(value.data()));
    return result;
}

std::string recipeName(JNIEnv* env, jbyteArray id)
{
    const auto size = env->GetArrayLength(id);
    std::string name(static_cast<size_t>(size), '\0');
    if (size)
        env->GetByteArrayRegion(id, 0, size, reinterpret_cast<jbyte*>(name.data()));
    return name;
}

jobjectArray JNICALL evolvedRecipeNames(JNIEnv* env, jclass) noexcept
{
    try {
        const auto table = evolvedRecipes(reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)));
        const auto type = env->FindClass("[B");
        if (!type)
            return nullptr;
        auto result = env->NewObjectArray(table ? static_cast<jsize>(table->size) : 0, type, nullptr);
        env->DeleteLocalRef(type);
        if (!result || !table)
            return result;
        for (jsize i = 0; i < static_cast<jsize>(table->size); ++i) {
            auto item = bytes(env, table->name(static_cast<size_t>(i)));
            if (!item)
                return nullptr;
            env->SetObjectArrayElement(result, i, item);
            env->DeleteLocalRef(item);
            if (env->ExceptionCheck())
                return nullptr;
        }
        return result;
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
        return nullptr;
    }
}

jint JNICALL addEvolvedIngredient(JNIEnv* env, jclass, jlong world, jbyteArray name, jint base, jint ingredient) noexcept
{
    if (!name || !base || !ingredient || base == ingredient || networkRole() != NetworkRole::Standalone ||
        static_cast<uint64_t>(world) != worldSaveState().revision)
        return 0;
    try {
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        auto* context = NativeFishFrame::contextFor(image);
        const auto table = evolvedRecipes(image);
        if (!context || !table)
            return 0;
        const auto key = recipeName(env, name);
        const auto index = evolvedRecipeIndex(*table, key);
        if (!index || env->ExceptionCheck())
            return 0;
        if (auto* operation = activeEvolved) {
            if (operation->world != static_cast<uint64_t>(world) || operation->recipe != *index ||
                operation->base != static_cast<uint32_t>(base) ||
                operation->ingredient != static_cast<uint32_t>(ingredient))
                return 0;
            if (!operation->started) {
                operation->started = true;
                operation->result = operation->apply(operation->actor, operation->base, operation->ingredient,
                    operation->recipe, operation->context);
            }
            return static_cast<jint>(operation->result);
        }
        // The native preparer checks both original item IDs, their ownership, and the chosen ingredient.
        alignas(16) std::array<unsigned char, 0x20> request{};
        alignas(16) std::array<unsigned char, 0x54> prepared{};
        request[0] = evolvedActionKind;
        std::memcpy(request.data() + 4, &base, sizeof base);
        std::memcpy(request.data() + 0x18, &ingredient, sizeof ingredient);
        std::memcpy(request.data() + 0x1e, &*index, sizeof *index);
        auto* actor = const_cast<unsigned char*>(image + fiveAcPlayerRva);
        using Prepare = uint8_t (*)(unsigned char*, const unsigned char*, unsigned char*, void*);
        if (!reinterpret_cast<Prepare>(image + fiveAcPrepareEvolved)(actor, request.data(), prepared.data(), context))
            return 0;

        const auto result = reinterpret_cast<ApplyEvolved>(image + fiveAcApplyEvolved)(actor, static_cast<uint32_t>(base),
            static_cast<uint32_t>(ingredient), *index, context);
        if (!result || !nativeInventoryItem(image, result))
            return 0;
        using Award = void (*)(unsigned char*, unsigned, float, bool, void*);
        reinterpret_cast<Award>(image + fiveAcAwardSkillXp)(actor, cookingSkill, 3.f, true, context);
        return static_cast<jint>(result);
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
        return 0;
    }
}

jintArray itemIdArray(JNIEnv* env, const std::vector<uint32_t>& items, std::vector<jint>& scratch)
{
    static_assert(sizeof(jint) == sizeof(uint32_t));
    if (items.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()))
        throw std::runtime_error("Craft item IDs exceed the Java array limit");
    const auto count = static_cast<jsize>(items.size());
    const auto result = env->NewIntArray(count);
    if (result && count) {
        scratch.resize(items.size());
        std::memcpy(scratch.data(), items.data(), items.size() * sizeof(uint32_t));
        env->SetIntArrayRegion(result, 0, count, scratch.data());
    }
    return result;
}

jobjectArray inputIdArrays(JNIEnv* env, const CraftInputSelection& selection)
{
    const auto arrayType = env->FindClass("[I");
    if (!arrayType)
        return nullptr;
    const auto result = env->NewObjectArray(static_cast<jsize>(selection.size()), arrayType, nullptr);
    env->DeleteLocalRef(arrayType);
    if (!result)
        return nullptr;

    std::vector<jint> scratch;
    for (size_t index = 0; index < selection.size(); ++index) {
        const auto row = itemIdArray(env, selection[index], scratch);
        if (!row || env->ExceptionCheck())
            return nullptr;
        env->SetObjectArrayElement(result, static_cast<jsize>(index), row);
        env->DeleteLocalRef(row);
        if (env->ExceptionCheck())
            return nullptr;
    }
    return result;
}

jobject JNICALL readRecipe(JNIEnv* env, jclass, jbyteArray id)
{
    auto* recipes = activeCraftRecipes();
    if (!id || !recipes)
        return nullptr;
    try {
        const auto name = recipeName(env, id);
        if (env->ExceptionCheck())
            return nullptr;
        const auto recipe = recipes->find(name);
        if (!recipe)
            return nullptr;
        const auto type = env->FindClass("pzre/bridge/NativeCraftRecipes$Row");
        if (!type)
            return nullptr;
        const auto constructor = env->GetMethodID(type, "<init>", "([B[BIII)V");
        if (!constructor)
            return nullptr;
        const auto recipeName = bytes(env, recipe->name);
        if (!recipeName || env->ExceptionCheck())
            return nullptr;
        const auto category = bytes(env, recipe->category);
        if (!category || env->ExceptionCheck())
            return nullptr;
        return env->NewObject(type, constructor, recipeName, category, recipe->time, recipe->inputCount, recipe->outputCount);
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
        return nullptr;
    }
}

jboolean JNICALL requestRecipe(JNIEnv* env, jclass, jlong world, jbyteArray id, jboolean queue)
{
    if (!id)
        return JNI_FALSE;
    try {
        const auto name = recipeName(env, id);
        if (!env->ExceptionCheck() && NativeCraftActionFrame::request(static_cast<uint64_t>(world), name, queue != 0))
            return JNI_TRUE;
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
    }
    return JNI_FALSE;
}

jint JNICALL maxCrafts(JNIEnv* env, jclass, jlong world, jbyteArray id)
{
    if (!id)
        return 0;
    try {
        const auto name = recipeName(env, id);
        if (!env->ExceptionCheck())
            return NativeCraftActionFrame::maxCrafts(static_cast<uint64_t>(world), name);
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
    }
    return 0;
}

jint JNICALL queueCrafts(JNIEnv* env, jclass, jlong world, jbyteArray id, jint count)
{
    if (!id || count < 1 || count > NativeCraftActionFrame::batchLimit)
        return 0;
    try {
        const auto name = recipeName(env, id);
        if (!env->ExceptionCheck())
            return NativeCraftActionFrame::queueCrafts(static_cast<uint64_t>(world), name, count);
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
    }
    return 0;
}

jintArray JNICALL queueTrackedCrafts(JNIEnv* env, jclass, jlong world, jbyteArray id, jint count)
{
    if (!id)
        return env->NewIntArray(0);
    try {
        const auto name = recipeName(env, id);
        if (!env->ExceptionCheck()) {
            const auto tickets = NativeCraftActionFrame::queueTrackedCrafts(static_cast<uint64_t>(world), name, count);
            std::vector<jint> scratch;
            return itemIdArray(env, tickets, scratch);
        }
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
    }
    return nullptr;
}

jobjectArray JNICALL previewInputs(JNIEnv* env, jclass, jlong world, jbyteArray id)
{
    if (!id)
        return nullptr;
    try {
        const auto name = recipeName(env, id);
        if (env->ExceptionCheck())
            return nullptr;
        const auto selection = NativeCraftActionFrame::previewInputs(static_cast<uint64_t>(world), name);
        return selection ? inputIdArrays(env, *selection) : nullptr;
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
        return nullptr;
    }
}

jobjectArray JNICALL recipeNames(JNIEnv* env, jclass)
{
    try {
        auto* recipes = activeCraftRecipes();
        const auto names = recipes ? recipes->names() : std::vector<std::string>{};
        const auto type = env->FindClass("[B");
        if (!type)
            return nullptr;
        const auto result = env->NewObjectArray(static_cast<jsize>(names.size()), type, nullptr);
        if (!result)
            return nullptr;
        for (size_t index = 0; index < names.size(); ++index) {
            const auto name = bytes(env, names[index]);
            if (!name || env->ExceptionCheck())
                return nullptr;
            env->SetObjectArrayElement(result, static_cast<jsize>(index), name);
            env->DeleteLocalRef(name);
            if (env->ExceptionCheck())
                return nullptr;
        }
        return result;
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
        return nullptr;
    }
}

jobject outcomeRow(JNIEnv* env, jclass type, jmethodID constructor, const CraftOutcome& outcome)
{
    const auto name = bytes(env, outcome.recipe);
    if (!name || env->ExceptionCheck())
        return nullptr;
    const auto row = env->NewObject(type, constructor, static_cast<jlong>(outcome.sequence), name,
        static_cast<jint>(outcome.status));
    env->DeleteLocalRef(name);
    return row;
}

jobjectArray JNICALL outcomesAfter(JNIEnv* env, jclass, jlong world, jlong sequence)
{
    try {
        const auto outcomes = craftOutcomesAfter(static_cast<uint64_t>(world), static_cast<uint64_t>(sequence));
        const auto type = env->FindClass("pzre/bridge/NativeCraftRecipes$OutcomeRow");
        if (!type)
            return nullptr;
        const auto constructor = env->GetMethodID(type, "<init>", "(J[BI)V");
        if (!constructor)
            return nullptr;
        const auto result = env->NewObjectArray(static_cast<jsize>(outcomes.size()), type, nullptr);
        if (!result)
            return nullptr;

        for (size_t index = 0; index < outcomes.size(); ++index) {
            const auto row = outcomeRow(env, type, constructor, outcomes[index]);
            if (!row || env->ExceptionCheck())
                return nullptr;
            env->SetObjectArrayElement(result, static_cast<jsize>(index), row);
            env->DeleteLocalRef(row);
            if (env->ExceptionCheck())
                return nullptr;
        }
        return result;
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
        return nullptr;
    }
}

jobject JNICALL outcomeForTicket(JNIEnv* env, jclass, jlong world, jint ticket)
{
    if (ticket <= 0)
        return nullptr;
    try {
        const auto outcome = craftOutcomeForTicket(static_cast<uint64_t>(world), static_cast<uint32_t>(ticket));
        if (!outcome)
            return nullptr;
        const auto type = env->FindClass("pzre/bridge/NativeCraftRecipes$OutcomeRow");
        if (!type)
            return nullptr;
        const auto constructor = env->GetMethodID(type, "<init>", "(J[BI)V");
        return constructor ? outcomeRow(env, type, constructor, *outcome) : nullptr;
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
        return nullptr;
    }
}

jobject JNICALL itemsForOutcome(JNIEnv* env, jclass, jlong world, jlong sequence)
{
    try {
        const auto items = craftItemsForOutcome(static_cast<uint64_t>(world), static_cast<uint64_t>(sequence));
        if (!items)
            return nullptr;
        const auto type = env->FindClass("pzre/bridge/NativeCraftRecipes$CraftItemsRow");
        if (!type)
            return nullptr;
        const auto constructor = env->GetMethodID(type, "<init>", "([[I[I)V");
        if (!constructor)
            return nullptr;
        const auto inputs = inputIdArrays(env, items->matchedInputs);
        if (!inputs || env->ExceptionCheck())
            return nullptr;

        std::vector<uint32_t> outputPairs;
        outputPairs.reserve(items->createdItems.size() * 2);
        for (const auto& item : items->createdItems) {
            outputPairs.push_back(item.id);
            outputPairs.push_back(item.container);
        }
        std::vector<jint> scratch;
        const auto created = itemIdArray(env, outputPairs, scratch);
        if (!created || env->ExceptionCheck())
            return nullptr;
        return env->NewObject(type, constructor, inputs, created);
    } catch (const std::exception& failure) {
        reportFailure(env, failure.what());
        return nullptr;
    }
}
}

bool bindJavaCraftRecipes(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativeCraftRecipes");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("canReach"), const_cast<char*>("(JIIIII)Z"), reinterpret_cast<void*>(canReach)},
        {const_cast<char*>("readNative"), const_cast<char*>("([B)Lpzre/bridge/NativeCraftRecipes$Row;"),
            reinterpret_cast<void*>(readRecipe)},
        {const_cast<char*>("namesNative"), const_cast<char*>("()[[B"), reinterpret_cast<void*>(recipeNames)},
        {const_cast<char*>("evolvedNamesNative"), const_cast<char*>("()[[B"), reinterpret_cast<void*>(evolvedRecipeNames)},
        {const_cast<char*>("addEvolvedIngredientNative"), const_cast<char*>("(J[BII)I"),
            reinterpret_cast<void*>(addEvolvedIngredient)},
        {const_cast<char*>("requestNative"), const_cast<char*>("(J[BZ)Z"), reinterpret_cast<void*>(requestRecipe)},
        {const_cast<char*>("maxCraftsNative"), const_cast<char*>("(J[B)I"), reinterpret_cast<void*>(maxCrafts)},
        {const_cast<char*>("queueCraftsNative"), const_cast<char*>("(J[BI)I"), reinterpret_cast<void*>(queueCrafts)},
        {const_cast<char*>("queueTrackedCraftsNative"), const_cast<char*>("(J[BI)[I"),
            reinterpret_cast<void*>(queueTrackedCrafts)},
        {const_cast<char*>("previewInputsNative"), const_cast<char*>("(J[B)[[I"), reinterpret_cast<void*>(previewInputs)},
        {const_cast<char*>("outcomesAfterNative"), const_cast<char*>("(JJ)[Lpzre/bridge/NativeCraftRecipes$OutcomeRow;"),
            reinterpret_cast<void*>(outcomesAfter)},
        {const_cast<char*>("outcomeForTicketNative"), const_cast<char*>("(JI)Lpzre/bridge/NativeCraftRecipes$OutcomeRow;"),
            reinterpret_cast<void*>(outcomeForTicket)},
        {const_cast<char*>("itemsForOutcomeNative"), const_cast<char*>("(JJ)Lpzre/bridge/NativeCraftRecipes$CraftItemsRow;"),
            reinterpret_cast<void*>(itemsForOutcome)},
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    JavaVM* vm = nullptr;
    if (bound && env->GetJavaVM(&vm) == JNI_OK)
        evolvedVm.store(vm, std::memory_order_release);
    return bound;
}

extern "C" __declspec(dllexport) uint32_t PzreFiveAcEvolvedApply(unsigned char* actor, uint32_t base,
    uint32_t ingredient, int64_t recipe, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto apply = reinterpret_cast<ApplyEvolved>(image + fiveAcApplyEvolved);
    auto* vm = evolvedVm.load(std::memory_order_acquire);
    if (!vm || !context || actor != image + fiveAcPlayerRva || activeEvolved ||
        networkRole() != NetworkRole::Standalone)
        return apply(actor, base, ingredient, recipe, context);
    const auto table = evolvedRecipes(image);
    if (!table || recipe < 0 || recipe >= table->size)
        return apply(actor, base, ingredient, recipe, context);
    const auto name = table->name(static_cast<size_t>(recipe));
    auto* env = name.empty() ? nullptr : javaEnvironment(vm);
    if (!env)
        return apply(actor, base, ingredient, recipe, context);

    EvolvedOperation operation{env, worldSaveState().revision, name, apply, actor, base, ingredient, recipe, context};
    const NativeFishFrame fish(image, context);
    const NativePlayerVitalsFrame items(image, context, true);
    activeEvolved = &operation;
    try {
        if (hasJavaLuaWorldScope())
            dispatchEvolved(&operation);
        else
            runLuaJavaWorldCallback(image, context, nullptr, dispatchEvolved, &operation);
    } catch (const std::exception& failure) {
        log("Could not dispatch the Java evolved recipe", failure.what());
    }
    activeEvolved = nullptr;
    if (env->ExceptionCheck()) {
        log("Java evolved recipe dispatch failed");
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    return operation.started ? operation.result : apply(actor, base, ingredient, recipe, context);
}
}
