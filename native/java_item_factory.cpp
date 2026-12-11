#include "java_item_factory.hpp"
#include "java_values.hpp"
#include "runtime.hpp"

namespace pzre {

bool bindJavaItemFactory(JNIEnv* env, const ItemEdits& items) noexcept
{
    if (!ef4Layout() && !deb8Layout())
        return true;
    if (!items.available())
        return false;
    try {
        JavaLocals locals(env);
        if (!locals.ok)
            return false;
        const auto factory = env->FindClass("pzre/bridge/NativeItemFactory");
        if (!factory)
            return false;
        const auto install = env->GetStaticMethodID(factory, "installDefinitions", "([Ljava/lang/String;[I)V");
        if (!install)
            return false;
        const auto stringClass = env->FindClass("java/lang/String");
        if (!stringClass)
            return false;

        // Detached items can be constructed before the game publishes a world.
        std::vector<std::string> definitions;
        std::vector<jint> kinds;
        for (auto name : items.names()) {
            if (const auto kind = items.kind(name)) {
                definitions.emplace_back(std::string(items.moduleName(name)) + '.' + std::string(items.typeName(name)));
                kinds.push_back(*kind);
            }
        }
        const auto count = static_cast<jsize>(definitions.size());
        const auto array = env->NewObjectArray(count, stringClass, nullptr);
        const auto nativeKinds = env->NewIntArray(count);
        if (!array || !nativeKinds)
            return false;
        for (size_t index = 0; index < definitions.size(); ++index) {
            const auto type = javaString(env, definitions[index]);
            if (!type)
                return false;
            env->SetObjectArrayElement(array, static_cast<jsize>(index), type);
            env->DeleteLocalRef(type);
            if (env->ExceptionCheck())
                return false;
        }
        if (count)
            env->SetIntArrayRegion(nativeKinds, 0, count, kinds.data());
        if (env->ExceptionCheck())
            return false;
        env->CallStaticVoidMethod(factory, install, array, nativeKinds);
        return !env->ExceptionCheck();
    } catch (const std::exception& error) {
        log("Could not bind the Java item factory", error.what());
        return false;
    }
}
}
