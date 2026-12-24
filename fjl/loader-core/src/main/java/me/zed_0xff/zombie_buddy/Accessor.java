package me.zed_0xff.zombie_buddy;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;

/** Legacy field/method lookup ABI used by existing ZombieBuddy 2.x mods. */
public final class Accessor {
    private Accessor() {}

    public static Class<?> findClass(String... names) {
        if (names == null) return null;
        for (String name : names) {
            if (name == null || name.isBlank()) continue;
            try { return Class.forName(name.replace('/', '.'), true, ClassLoader.getSystemClassLoader()); }
            catch (ClassNotFoundException | LinkageError ignored) { }
        }
        return null;
    }

    public static Field findField(Class<?> type, String... names) {
        if (names == null) return null;
        for (String name : names) {
            if (name == null || name.isBlank()) continue;
            for (Class<?> owner = type; owner != null; owner = owner.getSuperclass()) {
                try { return owner.getDeclaredField(name); }
                catch (NoSuchFieldException ignored) { }
            }
        }
        return null;
    }

    public static Method findNoArgMethod(Class<?> type, String name) {
        return findExactMethod(type, name, new Class<?>[0]);
    }

    private static Method findExactMethod(Class<?> type, String name, Class<?>[] parameters) {
        if (name == null || name.isBlank()) return null;
        for (Class<?> owner = type; owner != null; owner = owner.getSuperclass()) {
            try { return owner.getDeclaredMethod(name, parameters == null ? new Class<?>[0] : parameters); }
            catch (NoSuchMethodException ignored) { }
        }
        return null;
    }

    public static <T> T tryGet(Object receiver, String name, T fallback) {
        if (receiver == null || name == null || name.isBlank()) return fallback;
        Class<?> type = receiver instanceof Class<?> cls ? cls : receiver.getClass();
        return tryGet(receiver instanceof Class<?> ? null : receiver, findField(type, name), fallback);
    }

    @SuppressWarnings("unchecked")
    public static <T> T tryGet(Object receiver, Field field, T fallback) {
        if (field == null || receiver == null && !Modifier.isStatic(field.getModifiers())) return fallback;
        try {
            field.setAccessible(true);
            return (T) field.get(receiver);
        } catch (Throwable ignored) { return fallback; }
    }

    public static <T> boolean trySet(Object receiver, Field field, T value) {
        if (field == null || receiver == null && !Modifier.isStatic(field.getModifiers())) return false;
        try {
            field.setAccessible(true);
            field.set(receiver, value);
            return true;
        } catch (Throwable ignored) { return false; }
    }

    public static Object callExact(Object receiver, String name, Class<?>[] parameters, Object... arguments)
            throws ReflectiveOperationException {
        if (receiver == null || name == null || name.isBlank())
            throw new IllegalArgumentException("obj and methodName must be non-null and non-empty");
        Method method = findExactMethod(receiver.getClass(), name, parameters);
        if (method == null) throw new NoSuchMethodException(name);
        method.setAccessible(true);
        return method.invoke(receiver, arguments);
    }
}
