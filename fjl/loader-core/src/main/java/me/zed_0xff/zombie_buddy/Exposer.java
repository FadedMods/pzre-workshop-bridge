package me.zed_0xff.zombie_buddy;

import java.lang.annotation.*;
import java.lang.reflect.Method;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/** FJL implementation of the upstream class-exposure API; no game classes are linked during premain. */
public final class Exposer {
    @Retention(RetentionPolicy.RUNTIME)
    @Target(ElementType.TYPE)
    public @interface LuaClass { String name() default ""; }
    private static final Map<Class<?>, String> CLASSES = new LinkedHashMap<>();
    private record Exposure(Object environment, Object exposer) {}
    private static final Map<Class<?>, Exposure> EXPOSED = new LinkedHashMap<>();
    private record NamedMethod(Class<?> type,String name) {}
    private static final Map<NamedMethod, Exposure> METHODS = new LinkedHashMap<>();
    private static boolean ready;
    private Exposer() {}

    public static synchronized void exposeClass(Class<?> type) {
        LuaClass annotation = type.getAnnotation(LuaClass.class);
        exposeClass(type, annotation == null ? "" : annotation.name());
    }
    public static synchronized void exposeClass(Class<?> type, String name) {
        CLASSES.putIfAbsent(type, name == null ? "" : name);
        if (ready) afterExposeAll();
    }
    public static boolean exposeClass(String name) {
        try { exposeClass(Class.forName(name, true, ClassLoader.getSystemClassLoader())); return true; }
        catch (ClassNotFoundException missing) { return false; }
    }
    public static void exposeClassToLua(Class<?> type) { exposeClass(type); }
    public static boolean exposeClassToLua(String name) { return exposeClass(name); }
    public static synchronized List<Class<?>> getExposedClasses() { return List.copyOf(CLASSES.keySet()); }
    public static synchronized boolean isClassExposed(Class<?> type) { return CLASSES.containsKey(type); }

    public static synchronized void exposeMethod(Class<?> type,String methodName) {
        if(type==null || methodName==null || methodName.isBlank()) return;
        METHODS.putIfAbsent(new NamedMethod(type,methodName),null);
        if(ready) afterExposeAll();
    }
    public static void exposeMethod(String className,String methodName) {
        if(className==null || className.isBlank()) return;
        try { exposeMethod(Class.forName(className,false,ClassLoader.getSystemClassLoader()),methodName); }
        catch(ClassNotFoundException missing) { /* Upstream treats missing optional classes as a no-op. */ }
    }

    public static synchronized void afterExposeAll() {
        try {
            Class<?> manager = Class.forName("zombie.Lua.LuaManager", false, ClassLoader.getSystemClassLoader());
            Object exposer = manager.getField("exposer").get(null);
            Object environment = manager.getField("env").get(null);
            if (exposer == null || environment == null) return;
            Object platform = manager.getField("platform").get(null);
            ready = true;
            for (Map.Entry<Class<?>, String> entry : CLASSES.entrySet()) {
                Class<?> type = entry.getKey();
                Exposure previous = EXPOSED.get(type);
                if (previous != null && previous.environment() == environment && previous.exposer() == exposer) continue;
                String name = entry.getValue().isBlank() ? type.getSimpleName() : entry.getValue();
                String[] parts = name.split("\\.");
                Object table = environment;
                for (int i = 0; i < parts.length - 1; i++) {
                    Object child = call(table, "rawget", parts[i]);
                    if (child == null) {
                        child = call(platform, "newTable");
                        call(table, "rawset", parts[i], child);
                    }
                    table = child;
                }
                call(exposer, "setExposed", type);
                call(exposer, "exposeLikeJavaRecursively", type, table);
                String leaf = parts[parts.length - 1];
                if (!leaf.equals(type.getSimpleName())) {
                    call(table, "rawset", leaf, call(table, "rawget", type.getSimpleName()));
                    call(table, "rawset", type.getSimpleName(), null);
                }
                EXPOSED.put(type, new Exposure(environment, exposer));
            }
            if (CLASSES.containsKey(ZombieBuddy.class)) {
                Object provider = call(environment, "rawget", "ZombieBuddy");
                Object activeMods = call(provider, "rawget", "getActiveJavaModsTable");
                if (activeMods == null) throw new NoSuchMethodException("ZombieBuddy.getActiveJavaModsTable");
                call(provider, "rawset", "getActiveJavaMods", activeMods);
            }
            for(var entry:METHODS.entrySet()) {
                Exposure prior=entry.getValue();
                if(prior!=null && prior.environment()==environment && prior.exposer()==exposer) continue;
                NamedMethod requested=entry.getKey();
                for(Method method:requested.type().getDeclaredMethods()) {
                    if(!method.getName().equals(requested.name())) continue;
                    if(java.lang.reflect.Modifier.isStatic(method.getModifiers())) {
                        Object container=call(environment,"rawget",requested.type().getSimpleName());
                        if(container==null) {
                            Class<?> tableClass=Class.forName("se.krka.kahlua.vm.KahluaTable",false,manager.getClassLoader());
                            Method create=null;
                            for(Class<?> cursor=exposer.getClass();cursor!=null && create==null;cursor=cursor.getSuperclass()) {
                                try {create=cursor.getDeclaredMethod("createTableStructure",tableClass,String[].class);}
                                catch(NoSuchMethodException ignored) {}
                            }
                            if(create==null) throw new NoSuchMethodException("createTableStructure");
                            create.setAccessible(true);
                            container=create.invoke(exposer,environment,requested.type().getName().replace('$','.').split("\\."));
                        }
                        call(exposer,"exposeGlobalClassFunction",container,requested.type(),method,requested.name());
                    } else call(exposer,"exposeMethod",requested.type(),method,requested.name(),environment);
                }
                entry.setValue(new Exposure(environment,exposer));
            }
        } catch (ClassNotFoundException ignored) {
            // Unit tests and non-PZ hosts do not have a Lua runtime.
        } catch (ReflectiveOperationException failure) {
            throw new IllegalStateException("FJL could not expose ZombieBuddy Java classes to Lua", failure);
        }
    }

    private static Object call(Object target, String name, Object... arguments) throws ReflectiveOperationException {
        outer: for (Method method : target.getClass().getMethods()) {
            if (!method.getName().equals(name) || method.getParameterCount() != arguments.length) continue;
            Class<?>[] types = method.getParameterTypes();
            for (int i = 0; i < types.length; i++) if (arguments[i] != null && !types[i].isInstance(arguments[i])) continue outer;
            return method.invoke(target, arguments);
        }
        throw new NoSuchMethodException(target.getClass().getName() + "." + name);
    }
}
