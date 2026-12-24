package me.zed_0xff.zombie_buddy.annotations;

import java.lang.annotation.*;

/** Supported upstream annotation ABI, implemented by FJL. See THIRD-PARTY-NOTICES. */
@Retention(RetentionPolicy.RUNTIME)
@Target(ElementType.TYPE)
public @interface Patch {
    String className();
    String methodName();
    boolean isAdvice() default true;
    boolean warmUp() default false;
    boolean strictMatch() default false;
    boolean debug() default false;
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.METHOD)
    @interface OnEnter { boolean skipOn() default false; }
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.METHOD)
    @interface OnExit { Class<? extends Throwable> onThrowable() default NoException.class; Class<? extends Throwable> suppress() default NoException.class; }
    abstract class NoException extends Throwable {}
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.PARAMETER)
    @interface Return { boolean readOnly() default true; }
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.PARAMETER)
    @interface Thrown { boolean readOnly() default true; }
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.PARAMETER)
    @interface This { boolean readOnly() default true; }
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.PARAMETER)
    @interface Argument { int value() default 0; boolean readOnly() default true; boolean optional() default false; }
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.PARAMETER)
    @interface AllArguments { boolean readOnly() default true; }
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.PARAMETER)
    @interface Local { String value(); }
    @Retention(RetentionPolicy.RUNTIME) @Target({ElementType.PARAMETER, ElementType.METHOD, ElementType.FIELD})
    @interface Field {
        String[] value() default {};
        String[] name() default {};
        Class<?> declaringType() default void.class;
        boolean readOnly() default true;
        boolean optional() default false;
    }
    @Retention(RetentionPolicy.RUNTIME) @Target({ElementType.PARAMETER, ElementType.METHOD})
    @interface FieldRW {
        String[] value() default {};
        String[] name() default {};
        Class<?> declaringType() default void.class;
        boolean optional() default false;
    }
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.METHOD)
    @interface Method { String[] value() default {}; }
    @Retention(RetentionPolicy.RUNTIME) @Target({ElementType.METHOD, ElementType.PARAMETER})
    @interface RuntimeType {}
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.PARAMETER)
    @interface NameMap {}
    @Retention(RetentionPolicy.RUNTIME) @Target(ElementType.TYPE)
    @interface TypeAlias { String value(); }
    @Retention(RetentionPolicy.RUNTIME) @Target({ElementType.FIELD, ElementType.PARAMETER})
    @interface MemberHandle {
        String[] value() default {}; String[] name() default {};
        String className() default ""; Class<?> owner() default void.class;
        boolean optional() default false;
        Class<?> returnType() default void.class; Class<?>[] parameterTypes() default {};
        Class<?> type() default void.class;
    }
    @Retention(RetentionPolicy.RUNTIME) @Target({ElementType.FIELD, ElementType.PARAMETER})
    @interface MethodHandle {
        String[] value() default {}; String[] name() default {};
        String className() default ""; Class<?> owner() default void.class;
        boolean optional() default false;
        Class<?> returnType() default void.class; Class<?>[] parameterTypes() default {};
    }
    @Retention(RetentionPolicy.RUNTIME) @Target({ElementType.FIELD, ElementType.PARAMETER})
    @interface VarHandle {
        String[] value() default {}; String[] name() default {};
        String className() default ""; Class<?> owner() default void.class;
        boolean optional() default false; Class<?> type() default void.class;
    }
    final class NameStore {
        private static final java.util.concurrent.ConcurrentHashMap<String, java.util.Map<String, String>> VALUES =
                new java.util.concurrent.ConcurrentHashMap<>();
        private NameStore() {}
        public static java.util.Map<String, String> get(String key) { return VALUES.get(key); }
        public static void put(String key, java.util.Map<String, String> map) {
            if (map != null) VALUES.put(key, java.util.Map.copyOf(map));
        }
    }
}
