package me.zed_0xff.zombie_buddy;

import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.lang.invoke.VarHandle;
import java.lang.reflect.Field;
import java.lang.reflect.Method;

/** The upstream handle lookup surface, with inherited fields and ordered name fallbacks. */
public final class Reflect {
    private final Class<?> type;
    private Reflect(Class<?> type) { this.type = type; }
    public static Reflect on(Object subject) {
        if (subject instanceof Class<?> type) return new Reflect(type);
        if (subject instanceof String name) {
            try { return new Reflect(Class.forName(name, false, ClassLoader.getSystemClassLoader())); }
            catch (ClassNotFoundException ignored) { return new Reflect(null); }
        }
        return new Reflect(subject == null ? null : subject.getClass());
    }
    public Class<?> getType() { return type; }
    public boolean isPresent() { return type != null; }
    public VarHandle getVarHandle(Class<?> fieldType, String... names) {
        for (String name : names) for (Class<?> owner = type; owner != null; owner = owner.getSuperclass()) {
            try {
                Field field = owner.getDeclaredField(name);
                if (field.getType() != fieldType) continue;
                return MethodHandles.privateLookupIn(owner, MethodHandles.lookup()).unreflectVarHandle(field);
            } catch (ReflectiveOperationException ignored) { }
        }
        return null;
    }
    public MethodHandle getMethodHandle(Class<?> returnType, String... names) {
        return getMethodHandle(returnType, new Class<?>[0], names);
    }
    public MethodHandle getMethodHandle(Class<?> returnType, Class<?>[] parameters, String... names) {
        for (String name : names) for (Class<?> owner = type; owner != null; owner = owner.getSuperclass()) {
            try {
                Method method = owner.getDeclaredMethod(name, parameters);
                if (method.getReturnType() != returnType) continue;
                return MethodHandles.privateLookupIn(owner, MethodHandles.lookup()).unreflect(method);
            } catch (ReflectiveOperationException ignored) { }
        }
        return null;
    }
    public MethodHandle getMethodHandle(MethodType signature, String... names) {
        return getMethodHandle(signature.returnType(), signature.parameterArray(), names);
    }
}
