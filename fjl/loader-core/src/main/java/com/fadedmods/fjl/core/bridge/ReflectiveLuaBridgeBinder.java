package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.core.multiplayer.MultiplayerHandshakeService;
import com.fadedmods.fjl.core.enabled.PluginSelectionSession;
import com.fadedmods.fjl.core.enabled.MultiplayerSelectionGuard;

import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.List;

/**
 * Binds a small set of JavaFunction callbacks without compiling against or bundling PZ/Kahlua.
 */
final class ReflectiveLuaBridgeBinder {

    private static volatile WeakReference<Object> lastBoundTable = new WeakReference<>(null);

    private ReflectiveLuaBridgeBinder() {
    }

    static boolean isBound() {
        return lastBoundTable.get() != null;
    }

    static synchronized void bind(LuaBridgeFacade facade, FJLLogger logger) throws ReflectiveOperationException {
        ClassLoader gameLoader = Thread.currentThread().getContextClassLoader();
        if (gameLoader == null) {
            gameLoader = ReflectiveLuaBridgeBinder.class.getClassLoader();
        }
        Class<?> luaManager = Class.forName("zombie.Lua.LuaManager", false, gameLoader);
        Object environment = luaManager.getField("env").get(null);
        Object caller = luaManager.getField("caller").get(null);
        Object thread = luaManager.getField("thread").get(null);
        if (environment == null || caller == null || thread == null) {
            throw new IllegalStateException("PZ Lua runtime fields are not initialized");
        }
        Method rawGet = environment.getClass().getMethod("rawget", Object.class);
        Object bridgeTable = rawGet.invoke(environment, "FadedJavaLoaderBridge");
        if (bridgeTable == null) {
            throw new IllegalStateException("FadedJavaLoaderBridge Lua table was not created");
        }
        if (bridgeTable == lastBoundTable.get()) {
            logger.debug("FJL Lua bridge already bound to the current Lua table");
            return;
        }

        Class<?> javaFunction = Class.forName("se.krka.kahlua.vm.JavaFunction", false, gameLoader);
        Method rawSet = bridgeTable.getClass().getMethod("rawset", Object.class, Object.class);

        bindFunction(bridgeTable, rawSet, javaFunction, "compareManifests", logger, args -> {
            requireArgs("compareManifests", args, 2);
            String mismatch = facade.compareManifests(stringArg(args, 0), stringArg(args, 1));
            return new Object[]{mismatch == null, mismatch};
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "beginHandshake", logger, args -> {
            requireArgs("beginHandshake", args, 1);
            MultiplayerHandshakeService.Challenge challenge = facade.beginHandshake(stringArg(args, 0));
            return new Object[]{challenge.nonce(), (double) challenge.deadlineMillis(),
                    challenge.serverDigest(), (double) challenge.protocolVersion()};
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "validateHandshake", logger, args -> {
            requireArgs("validateHandshake", args, 5);
            MultiplayerHandshakeService.Validation validation = facade.validateHandshake(
                    stringArg(args, 0), intArg(args, 1), stringArg(args, 2),
                    stringArg(args, 3), stringArg(args, 4));
            return new Object[]{validation.accepted(), validation.message()};
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "isHandshakeExpired", logger, args -> {
            requireArgs("isHandshakeExpired", args, 1);
            return new Object[]{facade.isHandshakeExpired(stringArg(args, 0))};
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "forgetHandshake", logger, args -> {
            requireArgs("forgetHandshake", args, 1);
            facade.forgetHandshake(stringArg(args, 0));
            return new Object[0];
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "disconnectPlayer", logger, args -> {
            requireArgs("disconnectPlayer", args, 2);
            return new Object[]{facade.disconnectPlayer(args.get(0), stringArg(args, 1))};
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "getServerDigest", logger,
                args -> new Object[]{facade.getServerDigest()});
        bindFunction(bridgeTable, rawSet, javaFunction, "getHandshakeTimeoutMs", logger,
                args -> new Object[]{(double) facade.getHandshakeTimeoutMillis()});
        bindFunction(bridgeTable, rawSet, javaFunction, "getProtocolVersion", logger,
                args -> new Object[]{(double) facade.getProtocolVersion()});
        bindFunction(bridgeTable, rawSet, javaFunction, "isSafeMode", logger,
                args -> new Object[]{facade.isSafeMode()});
        bindFunction(bridgeTable, rawSet, javaFunction, "isBootstrapReady", logger,
                args -> new Object[]{facade.isAvailable() && !facade.isSafeMode()});
        bindFunction(bridgeTable, rawSet, javaFunction, "getRefusedPluginsJson", logger,
                args -> new Object[]{facade.getRefusedPluginsJson()});
        bindFunction(bridgeTable, rawSet, javaFunction, "getRefusalText", logger,
                args -> new Object[]{facade.getRefusalText()});
        bindFunction(bridgeTable, rawSet, javaFunction, "supportsGameCapability", logger, args -> {
            requireArgs("supportsGameCapability", args, 1);
            return new Object[]{facade.supportsGameCapability(stringArg(args, 0))};
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "getGamePlayerCount", logger, args -> {
            requireArgs("getGamePlayerCount", args, 1);
            String capability = stringArg(args, 0);
            Integer count = facade.getGamePlayerCount(capability);
            return count == null ? new Object[]{null, "Game player capability unavailable: " + capability}
                    : new Object[]{count.doubleValue()};
        });

        bindFunction(bridgeTable, rawSet, javaFunction, "checkSelection", logger, args -> {
            requireArgs("checkSelection", args, 2);
            PluginSelectionSession.Check result = PluginSelectionSession.INSTANCE.check(modListArg(args, 0), stringArg(args, 1));
            return new Object[]{result.compatible(), result.message(), result.restartPossible()};
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "restartSelection", logger, args -> {
            requireArgs("restartSelection", args, 2);
            PluginSelectionSession.Check result = PluginSelectionSession.INSTANCE.scheduleRestart(modListArg(args, 0), stringArg(args, 1));
            return new Object[]{result.compatible(), result.message()};
        });
        bindFunction(bridgeTable, rawSet, javaFunction, "takeResumeTarget", logger,
                args -> new Object[]{PluginSelectionSession.INSTANCE.takeResumeTarget()});
        bindFunction(bridgeTable, rawSet, javaFunction, "getResumeMods", logger,
                args -> new Object[]{PluginSelectionSession.INSTANCE.getResumeMods()});
        bindFunction(bridgeTable, rawSet, javaFunction, "getPendingServerMods", logger,
                args -> new Object[]{MultiplayerSelectionGuard.getPendingMods()});
        bindFunction(bridgeTable, rawSet, javaFunction, "getPendingServerTarget", logger,
                args -> new Object[]{MultiplayerSelectionGuard.getPendingTarget()});
        bindFunction(bridgeTable, rawSet, javaFunction, "getPendingServerMessage", logger,
                args -> new Object[]{MultiplayerSelectionGuard.getPendingMessage()});
        bindFunction(bridgeTable, rawSet, javaFunction, "clearPendingServerSelection", logger, args -> {
            MultiplayerSelectionGuard.clearPending();
            return new Object[0];
        });

        RuntimeLuaBridge.bindControls(bridgeTable,rawSet,javaFunction,logger);
        Object javaBind = bridgeTable.getClass().getMethod("rawget", Object.class)
                .invoke(bridgeTable, "_javaBind");
        if (javaBind == null) {
            throw new IllegalStateException("FadedJavaLoaderBridge._javaBind is missing");
        }
        Method protectedCall = findProtectedCall(caller.getClass());
        Object result = protectedCall.invoke(caller, thread, javaBind,
                new Object[]{facade.getLoaderVersion(), facade.getPluginManifestJson()});
        verifyLuaCallResult(result);
        lastBoundTable = new WeakReference<>(bridgeTable);
        var engine=com.fadedmods.fjl.core.LoaderEngine.getInstance();
        if (engine!=null && engine.getRuntimeIfCreated()!=null)
            RuntimeLuaBridge.attachIfReady(engine.getRuntimeIfCreated(),logger);
        logger.info("Bound FJL Lua multiplayer bridge (protocol=" + facade.getProtocolVersion() + ")");
    }

    static void bindFunction(
            Object table,
            Method rawSet,
            Class<?> javaFunction,
            String name,
            FJLLogger logger,
            BridgeCallable callable
    ) throws ReflectiveOperationException {
        InvocationHandler handler = (proxy, method, invocationArgs) -> {
            if (method.getDeclaringClass() == Object.class) {
                return switch (method.getName()) {
                    case "toString" -> "FJLJavaFunction[" + name + "]";
                    case "hashCode" -> System.identityHashCode(proxy);
                    case "equals" -> proxy == invocationArgs[0];
                    default -> null;
                };
            }
            if (!method.getName().equals("call") || invocationArgs == null || invocationArgs.length != 2) {
                throw new UnsupportedOperationException("Unexpected Kahlua callback method " + method);
            }
            Object frame = invocationArgs[0];
            int count = ((Number) invocationArgs[1]).intValue();
            try {
                List<Object> arguments = readArguments(frame, count);
                Object[] results = callable.call(arguments);
                return pushResults(frame, results);
            } catch (Throwable failure) {
                logger.error("FJL Lua bridge function " + name + " failed", failure);
                return pushResults(frame, new Object[]{false,
                        "FJL bridge error in " + name + ": " + safeMessage(failure)});
            }
        };
        Object proxy = Proxy.newProxyInstance(javaFunction.getClassLoader(),
                new Class<?>[]{javaFunction}, handler);
        rawSet.invoke(table, name, proxy);
    }

    private static List<Object> readArguments(Object frame, int count) throws ReflectiveOperationException {
        if (count < 0 || count > 16) {
            throw new IllegalArgumentException("invalid Lua argument count: " + count);
        }
        Method get = frame.getClass().getMethod("get", int.class);
        List<Object> arguments = new ArrayList<>(count);
        for (int i = 0; i < count; i++) {
            arguments.add(get.invoke(frame, i));
        }
        return arguments;
    }

    private static int pushResults(Object frame, Object[] results) throws ReflectiveOperationException {
        Method push = frame.getClass().getMethod("push", Object.class);
        for (Object result : results) {
            push.invoke(frame, result);
        }
        return results.length;
    }

    static Method findProtectedCall(Class<?> callerClass) throws NoSuchMethodException {
        for (Method method : callerClass.getMethods()) {
            Class<?>[] parameters = method.getParameterTypes();
            if (method.getName().equals("protectedCall") && parameters.length == 3
                    && parameters[2].isArray()) {
                return method;
            }
        }
        throw new NoSuchMethodException("LuaCaller.protectedCall(KahluaThread,Object,Object[])");
    }

    static void verifyLuaCallResult(Object result) throws ReflectiveOperationException {
        if (result == null) {
            throw new IllegalStateException("Lua _javaBind returned no call result");
        }
        Method isSuccess = result.getClass().getMethod("isSuccess");
        if (Boolean.TRUE.equals(isSuccess.invoke(result))) {
            return;
        }
        Object value = result.getClass().getMethod("getErrorString").invoke(result);
        String error = value == null ? "unknown Lua error" : value.toString();
        throw new IllegalStateException("FadedJavaLoaderBridge._javaBind failed: " + error);
    }

    private static void requireArgs(String function, List<Object> args, int count) {
        if (args.size() != count) {
            throw new IllegalArgumentException(function + " expected " + count + " arguments, got " + args.size());
        }
    }

    private static String stringArg(List<Object> args, int index) {
        Object value = args.get(index);
        if (!(value instanceof String text) || text.isBlank()) {
            throw new IllegalArgumentException("argument " + index + " must be a nonblank string");
        }
        return text;
    }

    private static int intArg(List<Object> args, int index) {
        Object value = args.get(index);
        if (!(value instanceof Number number)) {
            throw new IllegalArgumentException("argument " + index + " must be a number");
        }
        return number.intValue();
    }

    private static String modListArg(List<Object> args, int index) {
        if (!(args.get(index) instanceof String value)) throw new IllegalArgumentException("Expected mod ID list");
        return value;
    }

    private static String safeMessage(Throwable throwable) {
        String message = throwable.getMessage();
        if (message == null || message.isBlank()) {
            return throwable.getClass().getSimpleName();
        }
        return message.length() <= 512 ? message : message.substring(0, 512);
    }

    @FunctionalInterface
    interface BridgeCallable {
        Object[] call(List<Object> arguments) throws Exception;
    }
}
