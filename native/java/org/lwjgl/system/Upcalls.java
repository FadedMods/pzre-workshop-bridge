package org.lwjgl.system;

import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.lang.invoke.MethodHandle;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.ArrayDeque;
import java.util.Deque;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

/**
 * Bridge replacement for the stock libffi upcalls. The stock build dispatches
 * every upcall through CallbackI.callback(long, long); sound mods whose
 * upcalls only implement their SAM need the foreign-function dispatch the
 * message in their stub describes. Creating the stub from the SAM method
 * handle gives native callers exactly that. Compiled at a newer release
 * than the rest of the bridge (see build.ps1); only loaded on Java 22+.
 */
final class Upcalls {
    private static final Map<Long, Object> REGISTRY = new ConcurrentHashMap<>();

    private Upcalls() {
    }

    static long upcallCreate(Callback.Descriptor descriptor, Object instance) {
        Method sam = samOf(instance);
        try {
            MethodHandle handle = descriptor.lookup.unreflect(sam).bindTo(instance);
            MemorySegment stub = Linker.nativeLinker().upcallStub(handle, functionOf(sam), Arena.global());
            long address = stub.address();
            REGISTRY.put(address, instance);
            return address;
        } catch (IllegalAccessException failure) {
            throw new IllegalStateException("Cannot bind the upcall for " + instance.getClass().getName(), failure);
        }
    }

    static CallbackI upcallGet(long address) {
        return (CallbackI) REGISTRY.get(address);
    }

    static void upcallFree(long address) {
        REGISTRY.remove(address);
    }

    // The single abstract method of the CallbackI subinterface the instance
    // implements (its invoke), falling back to callback(long, long) itself.
    private static Method samOf(Object instance) {
        Set<Class<?>> seen = new HashSet<>();
        Deque<Class<?>> queue = new ArrayDeque<>();
        for (Class<?> type = instance.getClass(); type != null; type = type.getSuperclass()) {
            for (Class<?> iface : type.getInterfaces()) queue.add(iface);
        }
        Method found = null;
        while (!queue.isEmpty()) {
            Class<?> iface = queue.poll();
            if (!seen.add(iface)) continue;
            for (Class<?> parent : iface.getInterfaces()) queue.add(parent);
            if (iface == CallbackI.class || !CallbackI.class.isAssignableFrom(iface)) continue;
            for (Method method : iface.getDeclaredMethods()) {
                if (!Modifier.isAbstract(method.getModifiers())) continue;
                if (found != null && !found.equals(method))
                    throw new IllegalStateException("Multiple upcall methods on " + iface.getName());
                found = method;
            }
        }
        if (found != null) return found;
        try {
            return instance.getClass().getMethod("callback", long.class, long.class);
        } catch (NoSuchMethodException failure) {
            throw new IllegalStateException("No upcall method on " + instance.getClass().getName(), failure);
        }
    }

    private static FunctionDescriptor functionOf(Method sam) {
        Class<?>[] params = sam.getParameterTypes();
        ValueLayout[] layouts = new ValueLayout[params.length];
        for (int i = 0; i < params.length; i++) layouts[i] = layout(params[i]);
        Class<?> result = sam.getReturnType();
        return result == void.class
            ? FunctionDescriptor.ofVoid(layouts)
            : FunctionDescriptor.of(layout(result), layouts);
    }

    private static ValueLayout layout(Class<?> type) {
        if (type == long.class) return ValueLayout.JAVA_LONG;
        if (type == int.class) return ValueLayout.JAVA_INT;
        if (type == float.class) return ValueLayout.JAVA_FLOAT;
        if (type == byte.class || type == boolean.class) return ValueLayout.JAVA_BYTE;
        if (type == double.class) return ValueLayout.JAVA_DOUBLE;
        if (type == short.class) return ValueLayout.JAVA_SHORT;
        if (type == char.class) return ValueLayout.JAVA_CHAR;
        return ValueLayout.ADDRESS;
    }
}
