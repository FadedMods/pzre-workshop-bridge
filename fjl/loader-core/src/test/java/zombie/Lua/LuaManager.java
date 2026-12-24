package zombie.Lua;

import java.util.LinkedHashMap;
import java.util.Map;

public final class LuaManager {
    public static final FakeTable env = new FakeTable();
    public static final FakeCaller caller = new FakeCaller();
    public static final Object thread = new Object();
    public static int worldReads;
    public static void LoadDirBase(String ignored) { worldReads++; }
    public static FakeExposer exposer;
    public static final FakePlatform platform = new FakePlatform();

    private LuaManager() {
    }

    public static final class FakePlatform {
        public FakeTable newTable() { return new FakeTable(); }
    }

    public static final class FakeExposer {
        private final java.util.Set<Class<?>> exposed = new java.util.HashSet<>();
        public void setExposed(Class<?> type) {}
        public void exposeLikeJavaRecursively(Class<?> type, FakeTable table) {
            if (exposed.add(type)) {
                FakeTable methods = new FakeTable();
                for (var method : type.getMethods()) if (java.lang.reflect.Modifier.isStatic(method.getModifiers())) {
                    methods.rawset(method.getName(), method);
                }
                table.rawset(type.getSimpleName(), methods);
            }
        }
    }

    public static final class FakeTable {
        private final Map<Object, Object> values = new LinkedHashMap<>();

        public void rawset(Object key, Object value) {
            values.put(key, value);
        }

        public Object rawget(Object key) {
            return values.get(key);
        }

        public void clear() {
            values.clear();
        }
    }

    public static final class FakeCaller {
        public Object[] lastArguments;

        public FakeLuaReturn protectedCall(Object ignoredThread, Object ignoredFunction, Object... arguments) {
            lastArguments = arguments;
            return new FakeLuaReturn();
        }
    }

    public static final class FakeLuaReturn {
        public boolean isSuccess() {
            return true;
        }

        public String getErrorString() {
            return null;
        }
    }
}
