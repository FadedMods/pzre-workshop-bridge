#include "runtime.hpp"
#include "animation_variables.hpp"
#include "climate.hpp"
#include "context_menu.hpp"
#include "fjl_runtime.hpp"
#include "fork_perspective.hpp"
#include "java_actors.hpp"
#include "fish_school.hpp"
#include "item_model_render.hpp"
#include "java_craft_recipes.hpp"
#include "java_game_time.hpp"
#include "java_input.hpp"
#include "java_item_factory.hpp"
#include "java_transactions.hpp"
#include "lua_body_damage.hpp"
#include "lua_core.hpp"
#include "lua_tile_objects.hpp"
#include "model_preview.hpp"
#include "native_survivors.hpp"
#include "ragdoll_bridge.hpp"
#include "survivor_equipment.hpp"
#include "survivor_traversal.hpp"
#include "survivor_state.hpp"
#include "java_lua.hpp"
#include "java_sandbox.hpp"
#include <cstdlib>
#include <fstream>
#include "java_menu.hpp"
#include "java_ui_bridge.hpp"
#include "java_thread.hpp"
#include "java_population.hpp"
#include "java_values.hpp"
#include "world_feed.hpp"
#include "world_lifecycle.hpp"
#include "ui_sound.hpp"
#include "weapon_accessories.hpp"
#include "weapon_bridge.hpp"
#include <windows.h>
#include <jni.h>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <thread>

namespace pzre {
namespace {
thread_local ItemEdits* activeItems = nullptr;
thread_local const std::function<void()>* luaStartup = nullptr;
JavaVM* rotationVm = nullptr;
jclass rotationClass = nullptr;
jmethodID rotationMethod = nullptr;

void javaError(JNIEnv* env, const char* type, const char* message)
{
    const jclass error = env->FindClass(type);
    if (error) {
        env->ThrowNew(error, message);
        env->DeleteLocalRef(error);
    }
}

jdouble JNICALL getWeight(JNIEnv* env, jclass, jstring id)
{
    if (!activeItems || !id) {
        javaError(env, "java/lang/IllegalStateException", "Item API requires a startup callback and an item ID");
        return 0;
    }
    const char* text = env->GetStringUTFChars(id, nullptr);
    if (!text)
        return 0;
    const auto weight = activeItems->get(text);
    env->ReleaseStringUTFChars(id, text);
    if (!weight) {
        javaError(env, "java/lang/IllegalArgumentException", "Unknown or ambiguous native item");
        return 0;
    }
    return *weight;
}

void JNICALL setWeight(JNIEnv* env, jclass, jstring id, jdouble weight)
{
    if (!activeItems || !id) {
        javaError(env, "java/lang/IllegalStateException", "Item API requires a startup callback and an item ID");
        return;
    }
    const char* text = env->GetStringUTFChars(id, nullptr);
    if (!text)
        return;
    bool staged = false;
    try {
        staged = activeItems->set(text, weight);
    }
    catch (const std::exception&) { }
    env->ReleaseStringUTFChars(id, text);
    if (!staged)
        javaError(env, "java/lang/IllegalArgumentException", "Cannot stage item weight");
}

jboolean JNICALL hasItem(JNIEnv* env, jclass, jstring id)
{
    if (!activeItems) {
        javaError(env, "java/lang/IllegalStateException", "Item API requires a startup callback");
        return JNI_FALSE;
    }
    if (!id)
        return JNI_FALSE;
    const char* text = env->GetStringUTFChars(id, nullptr);
    if (!text)
        return JNI_FALSE;
    const bool found = activeItems->name(text).has_value();
    env->ReleaseStringUTFChars(id, text);
    return found ? JNI_TRUE : JNI_FALSE;
}

enum class ItemName { Native, Module, Type };

jstring itemIdentity(JNIEnv* env, jstring id, ItemName part)
{
    if (!activeItems) {
        javaError(env, "java/lang/IllegalStateException", "Item API requires a startup callback");
        return nullptr;
    }
    const char* text = id ? env->GetStringUTFChars(id, nullptr) : nullptr;
    if (!text)
        return nullptr;
    const auto name = activeItems->name(text);
    env->ReleaseStringUTFChars(id, text);
    if (!name)
        return nullptr;
    try {
        auto identity = *name;
        if (part == ItemName::Module)
            identity = activeItems->moduleName(*name);
        else if (part == ItemName::Type)
            identity = activeItems->typeName(*name);
        return env->NewStringUTF(std::string(identity).c_str());
    }
    catch (const std::exception& error) {
        javaError(env, "java/lang/IllegalStateException", error.what());
        return nullptr;
    }
}

jstring JNICALL resolveItemName(JNIEnv* env, jclass, jstring id) { return itemIdentity(env, id, ItemName::Native); }
jstring JNICALL itemModuleName(JNIEnv* env, jclass, jstring id) { return itemIdentity(env, id, ItemName::Module); }
jstring JNICALL itemTypeName(JNIEnv* env, jclass, jstring id) { return itemIdentity(env, id, ItemName::Type); }

jobjectArray JNICALL itemNames(JNIEnv* env, jclass)
{
    if (!activeItems) {
        javaError(env, "java/lang/IllegalStateException", "Item API requires a startup callback");
        return nullptr;
    }
    const jclass string = env->FindClass("java/lang/String");
    if (!string)
        return nullptr;
    const auto& names = activeItems->names();
    const jobjectArray result = env->NewObjectArray(static_cast<jsize>(names.size()), string, nullptr);
    env->DeleteLocalRef(string);
    if (!result)
        return nullptr;
    try {
        jsize index = 0;
        for (const auto name : names) {
            const jstring value = env->NewStringUTF(std::string(name).c_str());
            if (!value)
                return nullptr;
            env->SetObjectArrayElement(result, index++, value);
            env->DeleteLocalRef(value);
            if (env->ExceptionCheck())
                return nullptr;
        }
    }
    catch (const std::exception& error) {
        javaError(env, "java/lang/IllegalStateException", error.what());
        return nullptr;
    }
    return result;
}

void JNICALL finishItemEdits(JNIEnv*, jclass, jboolean commit)
{
    if (!activeItems)
        return;
    if (commit)
        activeItems->commit();
    else
        activeItems->discard();
}

struct JavaThread {
    JavaVM* vm = nullptr;
    ~JavaThread()
    {
        activeItems = nullptr;
        if (vm)
            vm->DetachCurrentThread();
    }
};

bool checkJava(JNIEnv* env, const char* operation)
{
    if (!env->ExceptionCheck())
        return true;
    log("Java exception", operation);
    env->ExceptionDescribe();
    env->ExceptionClear();
    return false;
}

void bindCharacterRotation(JavaVM* vm, JNIEnv* env)
{
    const jclass type = env->FindClass("pzre/bridge/CharacterRotation");
    if (!checkJava(env, "FindClass(CharacterRotation)") || !type)
        return;
    const jmethodID ready = env->GetStaticMethodID(type, "ready", "()Z");
    const jmethodID turn = ready ? env->GetStaticMethodID(type, "turn", "(D)D") : nullptr;
    if (checkJava(env, "Resolve the character preview bridge") && turn) {
        const bool enabled = env->CallStaticBooleanMethod(type, ready) == JNI_TRUE;
        if (checkJava(env, "Read the character preview status") && enabled) {
            rotationClass = static_cast<jclass>(env->NewGlobalRef(type));
            if (checkJava(env, "Retain the character preview class") && rotationClass) {
                rotationMethod = turn;
                rotationVm = vm;
            }
        }
    }
    env->DeleteLocalRef(type);
}

void JNICALL startLegacyLua(JNIEnv* env, jclass)
{
    if (!luaStartup) {
        javaError(env, "java/lang/IllegalStateException", "The Lua startup callback has expired");
        return;
    }
    try {
        JavaVM* vm = nullptr;
        if (env->GetJavaVM(&vm) != JNI_OK)
            throw std::runtime_error("The Java VM is unavailable");
        if (activeItems) {
            const bool bodyDamageBound = bindJavaBodyDamage(env, *activeItems);
            if (!checkJava(env, "Bind the native Java body damage") || !bodyDamageBound)
                log("Native Java body damage is unavailable");
        }
        const bool bound = bindJavaLua(vm, env);
        if (!checkJava(env, "Bind the FJL Lua lifecycle") || !bound)
            log("FJL Lua lifecycle is unavailable");
        if (!bindFjlRuntime(vm, env)) {
            checkJava(env, "Bind the FJL gameplay runtime");
            log("FJL gameplay runtime is unavailable");
        }
        (*luaStartup)();
    }
    catch (const std::exception& failure) { javaError(env, "java/lang/IllegalStateException", failure.what()); }
    catch (...) { javaError(env, "java/lang/IllegalStateException", "The native Lua startup failed"); }
}

void JNICALL noteLegacyJava(JNIEnv* env, jclass, jstring name, jint status, jstring detail)
{
    try {
        const auto plugin = name ? luaString(env, name) : std::string("Legacy Java");
        const auto reason = detail ? luaString(env, detail) : std::string();
        noteLoad(status == 2 ? "java-skip" : "java", plugin.c_str(), status != 0, reason.c_str());
        recordFjlPatchResult(plugin, status == 0 ? std::string_view(reason) : std::string_view{});
    }
    catch (const std::exception& error) {
        log("Could not report Java mod startup", error.what());
    }
}

std::optional<std::string> legacyWardrobe(JavaVM* vm, JNIEnv* env, const fs::path& profilePath,
    const std::function<void()>& startLua)
{
    const JavaLocals locals(env);
    if (!checkJava(env, "Allocate legacy Java local references") || !locals.ok)
        throw std::runtime_error("Cannot allocate Java startup references");
    const jclass legacy = env->FindClass("pzre/bridge/LegacyBoot");
    if (!checkJava(env, "FindClass(LegacyBoot)") || !legacy)
        throw std::runtime_error("Cannot load the legacy Java bootstrap");
    const JNINativeMethod methods[] = {
        {const_cast<char*>("startLua"), const_cast<char*>("()V"), reinterpret_cast<void*>(startLegacyLua)},
        {const_cast<char*>("noteJava"), const_cast<char*>("(Ljava/lang/String;ILjava/lang/String;)V"),
            reinterpret_cast<void*>(noteLegacyJava)}
    };
    const auto registered = env->RegisterNatives(legacy, methods, static_cast<jint>(std::size(methods)));
    if (!checkJava(env, "Register the FJL Lua startup") || registered != JNI_OK)
        throw std::runtime_error("Cannot register legacy Java startup methods");
    const jmethodID run = env->GetStaticMethodID(legacy, "run", "(Ljava/lang/String;)[B");
    if (!checkJava(env, "GetStaticMethodID(LegacyBoot.run)") || !run)
        throw std::runtime_error("Cannot resolve the legacy Java bootstrap entry");
    const jstring path = javaString(env, profilePath.u8string());
    if (!checkJava(env, "NewString(mod selection path)") || !path)
        throw std::runtime_error("Cannot open the launch selection in Java");
    luaStartup = &startLua;
    const auto asset = runLegacyJavaBoot(env, legacy, run, path);
    luaStartup = nullptr;
    if (!checkJava(env, "Legacy Java startup"))
        throw std::runtime_error("Legacy Java startup failed. See the Java log for details.");
    // The :RE menu branding is the bridge's own identity: bind it on every
    // launch, not only when a Java mod happened to load.
    if (!bindJavaMenu(vm, env))
        log("Java main-menu binding unavailable");
    checkJava(env, "Bind Java main menu");
    if (!bindJavaUiBridge(vm, env))
        log("Java UI bridge binding unavailable");
    checkJava(env, "Bind Java UI bridge");
    if (!bindFjlRuntime(vm, env)) {
        checkJava(env, "Bind the FJL gameplay runtime");
        log("FJL gameplay runtime is unavailable");
    }
    bindCharacterRotation(vm, env);
    if (!asset)
        return std::nullopt;
    std::string contents(static_cast<size_t>(env->GetArrayLength(asset)), '\0');
    env->GetByteArrayRegion(asset, 0, static_cast<jsize>(contents.size()), reinterpret_cast<jbyte*>(contents.data()));
    if (!checkJava(env, "Read edited wardrobe"))
        return std::nullopt;
    return contents;
}

std::optional<std::string> bootJava(const Config& config, ItemEdits& items, const std::function<void()>& startLua,
    const std::shared_ptr<const SandboxView>& sandbox)
{
    const fs::path bin = config.javaHome / L"bin";
    const fs::path jvm = bin / L"server" / L"jvm.dll";
    if (config.javaHome.empty() || !fs::is_regular_file(jvm))
        throw std::runtime_error("Configure a Windows x64 Java runtime");
    const DLL_DIRECTORY_COOKIE cookie = AddDllDirectory(bin.c_str());
    if (!cookie)
        throw std::runtime_error("Cannot add the Java runtime DLL directory");
    const HMODULE library = LoadLibraryExW(jvm.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!library) {
        RemoveDllDirectory(cookie);
        throw std::runtime_error("Could not load the selected jvm.dll");
    }

    using CreateVM = jint (JNICALL *)(JavaVM**, void**, void*);
    const FARPROC symbol = GetProcAddress(library, "JNI_CreateJavaVM");
    CreateVM create = nullptr;
    static_assert(sizeof create == sizeof symbol, "x64 function pointer");
    std::memcpy(&create, &symbol, sizeof create);
    if (!create) {
        FreeLibrary(library);
        RemoveDllDirectory(cookie);
        throw std::runtime_error("The selected JVM lacks JNI_CreateJavaVM");
    }

    const fs::path runtimeDir = config.profilePath.empty()
        ? fs::current_path() / L"workshop-bridge" / L"runtime"
        : config.profilePath.parent_path();
    std::string classPath = "-Djava.class.path=" + (runtimeDir / L"bridge.jar").u8string();
    if (config.legacyJava) {
        classPath += ";" + (runtimeDir / L"fjl.jar").u8string();
        if (!config.zombieBuddyApi.empty())
            classPath += ";" + config.zombieBuddyApi.u8string();
        if (!config.javaMath.empty())
            classPath += ";" + (runtimeDir / fs::u8path(config.javaMath)).u8string();
        std::error_code libsError;
        const fs::path gameLibs = runtimeDir / L"game-libs.jar";
        if (fs::is_regular_file(gameLibs, libsError))
            classPath += ";" + gameLibs.u8string();
    }
    int javaMajor = 25;
    try {
        std::ifstream rel(config.javaHome / L"release");
        std::string line;
        while (std::getline(rel, line)) {
            if (line.rfind("JAVA_VERSION=", 0) == 0) {
                const auto q = line.find('"');
                if (q != std::string::npos) {
                    const int parsed = std::atoi(line.c_str() + q + 1);
                    if (parsed > 0) javaMajor = parsed;
                }
                break;
            }
        }
    } catch (...) {}

    char reducedSignals[] = "-Xrs";
    std::string instrumentation = "-javaagent:" + (runtimeDir / L"bridge.jar").u8string();
    // Java audio mods drive FMOD through the foreign function API (Java 22+);
    // unnamed modules need native access granted explicitly on Java 22+.
    char nativeAccess[] = "--enable-native-access=ALL-UNNAMED";
    std::vector<JavaVMOption> options;
    options.push_back({classPath.data(), nullptr});
    options.push_back({reducedSignals, nullptr});
    if (javaMajor >= 22)
        options.push_back({nativeAccess, nullptr});
    if (config.legacyJava)
        options.push_back({instrumentation.data(), nullptr});
    JavaVMInitArgs args{};
    args.version = JNI_VERSION_1_8;
    args.nOptions = static_cast<jint>(options.size());
    args.options = options.data();
    log("Starting embedded JVM", (config.javaHome.u8string() + " (Java " + std::to_string(javaMajor) + ")").c_str());
    JNIEnv* env = nullptr;
    JavaThread attached;
    if (create(&attached.vm, reinterpret_cast<void**>(&env), &args) != JNI_OK || !env)
        throw std::runtime_error("JNI_CreateJavaVM failed");
    // HotSpot and its DLL search path are used for the lifetime of this process.
    log("Embedded JVM started");

    // FMOD is loaded from Java (LegacyBoot) so the library lands in the system
    // class loader's native scope, where the game's FMOD binding classes live.

    const jclass game = env->FindClass("pzre/bridge/Game");
    if (!checkJava(env, "FindClass(Game)") || !game)
        throw std::runtime_error("Cannot load the Java bridge classes");
    const JNINativeMethod methods[] = {
        {const_cast<char*>("getItemWeight"), const_cast<char*>("(Ljava/lang/String;)D"), reinterpret_cast<void*>(getWeight)},
        {const_cast<char*>("setItemWeight"), const_cast<char*>("(Ljava/lang/String;D)V"), reinterpret_cast<void*>(setWeight)},
        {const_cast<char*>("hasItem"), const_cast<char*>("(Ljava/lang/String;)Z"), reinterpret_cast<void*>(hasItem)},
        {const_cast<char*>("resolveItemName"), const_cast<char*>("(Ljava/lang/String;)Ljava/lang/String;"), reinterpret_cast<void*>(resolveItemName)},
        {const_cast<char*>("itemModuleName"), const_cast<char*>("(Ljava/lang/String;)Ljava/lang/String;"), reinterpret_cast<void*>(itemModuleName)},
        {const_cast<char*>("itemTypeName"), const_cast<char*>("(Ljava/lang/String;)Ljava/lang/String;"), reinterpret_cast<void*>(itemTypeName)},
        {const_cast<char*>("getItemNames"), const_cast<char*>("()[Ljava/lang/String;"), reinterpret_cast<void*>(itemNames)},
        {const_cast<char*>("finishItemEdits"), const_cast<char*>("(Z)V"), reinterpret_cast<void*>(finishItemEdits)}
    };
    const jint registered = env->RegisterNatives(game, methods, static_cast<jint>(sizeof methods / sizeof methods[0]));
    if (!checkJava(env, "RegisterNatives") || registered != JNI_OK)
        throw std::runtime_error("Cannot bind the Java item API");
    const bool worldBound = bindWorldFeed(env);
    if (!checkJava(env, "Bind the native world feed") || !worldBound)
        log("Native world feed is unavailable");
    const bool perspectiveBound = bindNativePerspective(env);
    if (!checkJava(env, "Bind the native perspective recorder") || !perspectiveBound)
        log("Native perspective recorder is unavailable");
    const bool perspectiveAtlasBound = bindNativePerspectiveAtlas(env);
    if (!checkJava(env, "Bind the native perspective atlas") || !perspectiveAtlasBound)
        log("Native perspective atlas is unavailable");
    const bool lifecycleBound = bindJavaWorldLifecycle(env);
    if (!checkJava(env, "Bind the native world lifecycle") || !lifecycleBound)
        log("Native world lifecycle is unavailable");
    const bool fishBound = bindNativeFishSchool(env);
    if (!checkJava(env, "Bind the native fish school") || !fishBound)
        log("Native fish school is unavailable");
    const bool zombiesBound = bindNativeZombies(env);
    if (!checkJava(env, "Bind the native zombie list") || !zombiesBound)
        log("Native zombie list is unavailable");
    const bool populationBound = bindNativePopulation(env);
    if (!checkJava(env, "Bind the native population map") || !populationBound)
        log("Native population map is unavailable");
    const bool tileSpritesBound = bindNativeTileSprites(env);
    if (!checkJava(env, "Bind the native tile sprites") || !tileSpritesBound)
        log("Native tile sprites are unavailable");
    const bool tilePropertiesBound = bindJavaTileProperties(env);
    if (!checkJava(env, "Bind the Java tile metadata") || !tilePropertiesBound)
        log("Java tile metadata is unavailable");
    const bool viewportBound = bindJavaViewport(env);
    if (!checkJava(env, "Bind the native viewport") || !viewportBound)
        log("Native viewport is unavailable");
    const bool inputBound = bindNativeInput(env);
    if (!checkJava(env, "Bind the native SDL input feed") || !inputBound)
        log("Native SDL input feed is unavailable");
    const bool viewpointOverlayBound = bindViewpointOverlay(env);
    if (!checkJava(env, "Bind the Viewpoint overlay surface") || !viewpointOverlayBound)
        log("Viewpoint overlay surface is unavailable");
    const bool javaUiBound = bindJavaUiBridge(attached.vm, env);
    if (!checkJava(env, "Bind the unified Java UI bridge") || !javaUiBound)
        log("Unified Java UI bridge is unavailable");
    if (ef4Layout()) {
        const bool soundBound = bindJavaUiSound(env);
        if (!checkJava(env, "Bind the native UI sound mixer") || !soundBound)
            log("Native UI sound mixer is unavailable");
    }
    const bool itemFactoryBound = bindJavaItemFactory(env, items);
    if (!checkJava(env, "Bind the native Java item factory") || !itemFactoryBound)
        log("Native Java item factory is unavailable");
    const bool recipesBound = bindJavaCraftRecipes(env);
    if (!checkJava(env, "Bind the native Java craft recipes") || !recipesBound)
        log("Native Java craft recipes are unavailable");
    const bool gameTimeBound = bindJavaGameTime(env);
    if (!checkJava(env, "Bind the native Java game clock") || !gameTimeBound)
        log("Native Java game clock is unavailable");
    if (!config.legacyJava) {
        const bool bodyDamageBound = bindJavaBodyDamage(env, items);
        if (!checkJava(env, "Bind the native Java body damage") || !bodyDamageBound)
            log("Native Java body damage is unavailable");
    }
    if (sandbox) {
        const bool sandboxBound = bindJavaSandbox(env, sandbox);
        if (!checkJava(env, "Bind the native Java sandbox") || !sandboxBound)
            log("Native Java sandbox options are unavailable");
    }
    const jclass bootstrap = env->FindClass("pzre/bridge/Bootstrap");
    if (!checkJava(env, "FindClass(Bootstrap)") || !bootstrap)
        throw std::runtime_error("Cannot load the Java bootstrap");
    const jmethodID run = env->GetStaticMethodID(bootstrap, "run", "(Ljava/lang/String;)V");
    if (!checkJava(env, "GetStaticMethodID(run)") || !run)
        throw std::runtime_error("Cannot resolve the Java bootstrap entry");

    activeItems = &items;
    std::optional<std::string> wardrobe;
    if (config.legacyJava) {
        try {
            wardrobe = legacyWardrobe(attached.vm, env, config.profilePath, startLua);
        }
        catch (const std::exception& error) {
            items.discard();
            log("Legacy Java startup error", error.what());
            noteLoad("runtime", "Legacy Java", false, error.what());
        }
    }
    const bool actorsBound = bindJavaActors(attached.vm, env);
    if (!checkJava(env, "Bind the native Java actors") || !actorsBound)
        log("Native Java actors are unavailable");
    const bool ragdollsBound = actorsBound && bindActorRagdolls(attached.vm, env);
    if (!checkJava(env, "Bind the native actor ragdoll lifecycle") || !ragdollsBound)
        log("Native actor ragdolls are unavailable");
    const bool transactionsBound = bindJavaTransactions(attached.vm, env, config.itemModules);
    if (!checkJava(env, "Bind the native Java transactions") || !transactionsBound)
        log("Native Java transactions are unavailable");
    const bool survivorsBound = bindNativeSurvivors(env);
    if (!checkJava(env, "Bind the native Java survivors") || !survivorsBound)
        log("Native Java survivors are unavailable");
    const bool animationBound = bindAnimationVariables(env);
    if (!checkJava(env, "Bind the native animation variables") || !animationBound)
        log("Native animation variables are unavailable");
    const bool modelPreviewsBound = bindModelPreviews(env);
    if (!checkJava(env, "Bind the native model preview renderer") || !modelPreviewsBound)
        log("Native model previews are unavailable");
    const bool weaponsBound = bindNativeWeapons(env);
    if (!checkJava(env, "Bind the native weapon data and combat") || !weaponsBound)
        log("Native weapon data and combat are unavailable");
    const bool equipmentBound = bindSurvivorEquipment(env, config.itemModules);
    if (!checkJava(env, "Bind the native Java equipment and inventory") || !equipmentBound)
        log("Native Java equipment and inventory are unavailable");
    if (ef4Layout() || deb8Layout() || eightELayout()) {
        const bool vitalsBound = bindNativeCharacterVitals(env);
        if (!checkJava(env, "Bind the native character vitals") || !vitalsBound)
            log("Native character vitals are unavailable");
    }
    if (ef4Layout()) {
        const bool accessoriesBound = bindNativeWeaponAccessories(env, config.itemModules);
        if (!checkJava(env, "Bind the native firearm accessories") || !accessoriesBound)
            log("Native firearm accessories are unavailable");
        const bool traversalBound = bindSurvivorTraversal(env);
        if (!checkJava(env, "Bind the native survivor traversal") || !traversalBound)
            log("Native survivor traversal is unavailable");
        const bool climateBound = bindNativeClimate(env);
        if (!checkJava(env, "Bind the live Java climate") || !climateBound)
            log("Native Java climate is unavailable");
    }
    const bool itemModelsBound = bindItemModelRendering(env, config);
    if (!checkJava(env, "Bind the native Java item models") || !itemModelsBound)
        log("Native Java item models are unavailable");
    items.discard();
    if (config.legacyJava)
        startLua();
    for (const auto& jar : config.jars) {
        const std::wstring path = jar.wstring();
        const jstring arg = env->NewString(reinterpret_cast<const jchar*>(path.data()), static_cast<jsize>(path.size()));
        if (!checkJava(env, "NewString(JAR path)") || !arg)
            continue;
        jvalue argument{};
        argument.l = arg;
        runJavaModBoot(env, bootstrap, run, &argument);
        const bool ok = checkJava(env, "onGameBoot");
        env->DeleteLocalRef(arg);
        if (ok) {
            items.commit();
            log("Java executed", jar.u8string().c_str());
            noteLoad("java", jar.u8string().c_str(), true);
        }
        else {
            items.discard();
            log("Java plugin failed", jar.u8string().c_str());
            noteLoad("java", jar.u8string().c_str(), false, "plugin failed");
        }
    }
    return wardrobe;
}
}

bool characterRotationAvailable() noexcept
{
    return rotationVm != nullptr;
}

std::optional<double> characterRotation(double angle)
{
    if (!rotationVm)
        return std::nullopt;
    JNIEnv* env = javaEnvironment(rotationVm);
    if (!env)
        return std::nullopt;
    const double changed = env->CallStaticDoubleMethod(rotationClass, rotationMethod, angle);
    return checkJava(env, "KJ original Java rotation") ? std::optional<double>(changed) : std::nullopt;
}

std::optional<std::string> runJava(const fs::path& runtime, const Config& config, ItemEdits& items,
    const std::function<void()>& startLua, const std::shared_ptr<const SandboxView>& sandbox)
{
    if (config.jars.empty() && !config.legacyJava)
        return std::nullopt;
    if (!fs::is_regular_file(runtime / L"bridge.jar") ||
        (config.legacyJava && !fs::is_regular_file(runtime / L"fjl.jar")))
        throw std::runtime_error("Install the Java bridge JAR alongside the fork");
    std::exception_ptr failure;
    std::optional<std::string> wardrobe;
    std::thread vm([&] {
        try {
            wardrobe = bootJava(config, items, startLua, sandbox);
        }
        catch (...) {
            failure = std::current_exception();
        }
    });
    vm.join();
    if (failure)
        std::rethrow_exception(failure);
    return wardrobe;
}
}
