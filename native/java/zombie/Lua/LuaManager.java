package zombie.Lua;

import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyRuntime;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.lang.reflect.Type;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.function.Consumer;
import pzre.bridge.NativeLua;
import se.krka.kahlua.integration.LuaCaller;
import se.krka.kahlua.j2se.J2SEPlatform;
import se.krka.kahlua.vm.LuaCallFrame;
import se.krka.kahlua.vm.KahluaTable;
import se.krka.kahlua.vm.KahluaThread;
import zombie.GameTime;
import zombie.characters.IsoPlayer;
import zombie.gameStates.ChooseGameInfo;
import zombie.iso.IsoCamera;
import zombie.iso.IsoCell;
import zombie.iso.IsoWorld;
import zombie.scripting.ScriptManager;
import zombie.scripting.objects.Item;

/** Vanilla Java entry points shared with the native Workshop runtime. */
public final class LuaManager {
    public static J2SEPlatform platform = new J2SEPlatform();
    public static KahluaTable env;
    public static LuaCaller caller;
    public static KahluaThread thread;
    public static Exposer exposer = new Exposer();
    private static volatile List<String> activeMods = List.of();
    private static Consumer<String> afterLuaFile = path -> {};

    public static final class Exposer {
        private final ClassValue<Map<String, MethodExport>> instanceMethods = new ClassValue<>() {
            @Override protected Map<String, MethodExport> computeValue(Class<?> type) {
                return new ConcurrentHashMap<>();
            }
        };

        public void setExposed(Class<?> type) {}

        public void exposeLikeJavaRecursively(Type type, KahluaTable table) {
            if (!(type instanceof Class<?> exposed) || !Modifier.isPublic(exposed.getModifiers())) return;
            KahluaTable exports = createTableStructure(table, new String[] { exposed.getSimpleName() });
            for (Method method : exposed.getMethods()) {
                if (method.isSynthetic() || method.getDeclaringClass() == Object.class ||
                        !Modifier.isPublic(method.getDeclaringClass().getModifiers())) continue;
                if (Modifier.isStatic(method.getModifiers()))
                    exposeGlobalClassFunction(exports, exposed, method, method.getName());
                else
                    exposeMethod(exposed, method, table);
            }
        }

        // The ZombieBuddy compatibility provider looks up the same helper as stock Kahlua.
        private KahluaTable createTableStructure(KahluaTable table, String[] path) {
            for (String name : path) {
                Object value = table.rawget(name);
                if (value == null) {
                    var child = platform.newTable();
                    table.rawset(name, child);
                    table = child;
                } else if (value instanceof KahluaTable child) {
                    table = child;
                } else {
                    throw new IllegalArgumentException("Java export would replace a Lua value: " + name);
                }
            }
            return table;
        }

        public void exposeMethod(Class<?> type, Method method, KahluaTable table) {
            exposeMethod(type, method, method.getName(), table);
        }

        public void exposeMethod(Class<?> type, Method method, String name, KahluaTable table) {
            Objects.requireNonNull(table);
            if (!Modifier.isPublic(method.getModifiers()) || !method.getDeclaringClass().isAssignableFrom(type)) {
                throw new IllegalArgumentException("Expected a public Lua export on " + type.getName() + ": " + method);
            }
            instanceMethods.get(type).computeIfAbsent(name, alias -> new MethodExport(alias, type)).add(method);
        }

        public NativeLua.ExportedFunction findInstanceMethod(Object object, String name) {
            return findInstanceMethod(object.getClass(), name);
        }

        private MethodExport findInstanceMethod(Class<?> type, String name) {
            MethodExport export = instanceMethods.get(type).get(name);
            if (export != null) return export;
            for (Class<?> contract : type.getInterfaces()) {
                export = findInstanceMethod(contract, name);
                if (export != null) return export;
            }
            Class<?> parent = type.getSuperclass();
            return parent == null ? null : findInstanceMethod(parent, name);
        }

        public void exposeGlobalClassFunction(KahluaTable table, Class<?> type, Method method, String name) {
            if (!Modifier.isStatic(method.getModifiers()) || !Modifier.isPublic(method.getModifiers()) ||
                    !method.getDeclaringClass().isAssignableFrom(type) || !method.canAccess(null)) {
                throw new IllegalArgumentException("Expected a public static Lua export: " + method);
            }
            Object previous = table.rawget(name);
            if (previous instanceof MethodExport export && export.receiverType == null) {
                export.add(method);
            } else {
                var export = new MethodExport(name, null);
                export.add(method);
                table.rawset(name, export);
            }
        }
    }

    private static final class MethodExport implements NativeLua.ExportedFunction {
        private record Target(Method method, Object[] arguments, int conversions) {}

        private final String name;
        private final Class<?> receiverType;
        private final CopyOnWriteArrayList<Method> methods = new CopyOnWriteArrayList<>();

        MethodExport(String name, Class<?> receiverType) {
            this.name = name;
            this.receiverType = receiverType;
        }

        void add(Method method) {
            methods.addIfAbsent(method);
        }

        @Override public int call(LuaCallFrame frame, int count) {
            int first = receiverType == null ? 0 : 1;
            Object receiver = count >= first && first != 0 ? frame.get(0) : null;
            if (receiverType != null && !receiverType.isInstance(receiver))
                throw new IllegalArgumentException("Expected " + receiverType.getName() + " as receiver of " + name);
            Target best = null;
            boolean ambiguous = false;
            for (Method method : methods) {
                Target candidate = match(method, frame, first, count - first);
                if (candidate == null) continue;
                if (best == null || candidate.conversions() < best.conversions()) {
                    best = candidate;
                    ambiguous = false;
                } else if (candidate.conversions() == best.conversions()) {
                    ambiguous = true;
                }
            }
            if (best == null || ambiguous)
                throw new IllegalArgumentException((ambiguous ? "Ambiguous Lua arguments for " : "Invalid Lua arguments for ") + name);
            try {
                Object result = best.method().invoke(Modifier.isStatic(best.method().getModifiers()) ? null : receiver,
                        best.arguments());
                return best.method().getReturnType() == void.class ? 0 : frame.push(result);
            } catch (InvocationTargetException failure) {
                Throwable cause = failure.getCause();
                if (cause instanceof RuntimeException error) throw error;
                if (cause instanceof Error error) throw error;
                throw new IllegalStateException(name + " failed: " + cause, cause);
            } catch (IllegalAccessException failure) {
                throw new IllegalStateException("Cannot call Lua export " + name, failure);
            }
        }

        private static Target match(Method method, LuaCallFrame frame, int first, int count) {
            Class<?>[] types = method.getParameterTypes();
            if (count != types.length) return null;
            Object[] arguments = new Object[count];
            int conversions = 0;
            for (int index = 0; index < count; index++) {
                Object value = frame.get(first + index);
                Class<?> type = types[index];
                if (type.isInstance(value) || type == boolean.class && value instanceof Boolean ||
                        type == double.class && value instanceof Double || value == null && !type.isPrimitive()) {
                    arguments[index] = value;
                    continue;
                }
                if (!(value instanceof Double number)) return null;
                Object converted = numberArgument(type, number);
                if (converted == null) return null;
                arguments[index] = converted;
                conversions++;
            }
            return new Target(method, arguments, conversions);
        }

        private static Object numberArgument(Class<?> type, double number) {
            if (type == float.class || type == Float.class) return (float) number;
            if (number != Math.rint(number)) return null;
            if ((type == int.class || type == Integer.class) && number >= Integer.MIN_VALUE && number <= Integer.MAX_VALUE)
                return (int) number;
            if ((type == short.class || type == Short.class) && number >= Short.MIN_VALUE && number <= Short.MAX_VALUE)
                return (short) number;
            if ((type == byte.class || type == Byte.class) && number >= Byte.MIN_VALUE && number <= Byte.MAX_VALUE)
                return (byte) number;
            if ((type == long.class || type == Long.class) && number >= -0x1.0p63 && number < 0x1.0p63)
                return (long) number;
            return null;
        }
    }

    private LuaManager() {}

    public static void setBridgeModSelection(List<String> ids) {
        activeMods = List.copyOf(ids);
    }

    public static void setBridgeLuaFileListener(Consumer<String> listener) {
        afterLuaFile = listener == null ? path -> {} : listener;
    }

    public static void init() {
        platform = new J2SEPlatform();
        env = NativeLua.globals();
        caller = new LuaCaller();
        thread = new KahluaThread(env);
        LuaEventManager.resetBridgeEvents();
        try {
            ZombieBuddyRuntime.onExposeAll();
        } catch (RuntimeException | LinkageError failure) {
            System.getLogger(LuaManager.class.getName()).log(System.Logger.Level.WARNING,
                    "Could not restore ZombieBuddy Lua exports", failure);
        }
    }

    public static Object RunLua(String path) {
        Object result = RunLuaInternal(path, false);
        afterLuaFile.accept(path);
        return result;
    }

    private static Object RunLuaInternal(String path, boolean rewriteEvents) {
        String resolved = zombie.ZomboidFileSystem.instance.getString(path);
        java.io.BufferedReader reader = new java.io.BufferedReader(new java.io.StringReader(""));
        try {
            if (rewriteEvents)
                throw new UnsupportedOperationException("Lua event rewriting requires stock Project Zomboid");
            reader.close();
        } catch (java.io.IOException closed) {
            throw new IllegalStateException(closed);
        }
        return NativeLua.evaluate(resolved);
    }

    public static final class GlobalObject {
        private GlobalObject() {}

        public static List<String> getActivatedMods() {
            return activeMods;
        }

        public static ChooseGameInfo.Mod getModInfoByID(String id) { return ChooseGameInfo.getModDetails(id); }

        public static ScriptManager getScriptManager() {
            return ScriptManager.instance;
        }

        public static ArrayList<Item> getAllItems() {
            return ScriptManager.instance.getAllItems();
        }

        public static IsoWorld getWorld() { return IsoWorld.instance; }
        public static IsoCell getCell() { return getWorld().getCell(); }
        public static IsoPlayer getPlayer() { return IsoPlayer.getInstance(); }
        public static IsoPlayer getSpecificPlayer(int player) { return IsoPlayer.players[player]; }
        public static int getNumActivePlayers() { return IsoPlayer.numPlayers; }
        public static GameTime getGameTime() { return GameTime.getInstance(); }
        public static int getPlayerScreenLeft(int player) { return IsoCamera.getScreenLeft(player); }
        public static int getPlayerScreenTop(int player) { return IsoCamera.getScreenTop(player); }
        public static int getPlayerScreenWidth(int player) { return IsoCamera.getScreenWidth(player); }
        public static int getPlayerScreenHeight(int player) { return IsoCamera.getScreenHeight(player); }

        public static long getTimestamp() {
            return getTimestampMs() / 1000L;
        }

        public static long getTimestampMs() {
            return System.currentTimeMillis();
        }
    
        public java.lang.Double getAverageFSP() { return null; }
}

    public static java.lang.Object getFunctionObject(java.lang.String p0) { return null; }
    public static java.lang.String getLuaCacheDir() { return ""; }
}
