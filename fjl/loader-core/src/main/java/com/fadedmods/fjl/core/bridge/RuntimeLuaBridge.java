package com.fadedmods.fjl.core.bridge;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.core.LoaderEngine;
import com.fadedmods.fjl.core.runtime.RuntimeServices;
import com.google.gson.Gson;
import java.lang.ref.WeakReference;
import java.lang.reflect.Method;
import java.util.*;

/** Loader-owned Lua resources; the published companion bridge does not need a content/version change. */
public final class RuntimeLuaBridge {
    private static final String RUNTIME_CHUNK = "FJL_Runtime.lua";
    private static final String RUNTIME_RESOURCE = "/fjl-runtime-lua/" + RUNTIME_CHUNK;
    private static WeakReference<Object> lastTable=new WeakReference<>(null);
    private static RuntimeServices lastRuntime;
    private RuntimeLuaBridge() {}
    static void bindControls(Object table,Method set,Class<?> function,FJLLogger logger) throws ReflectiveOperationException {
        ReflectiveLuaBridgeBinder.bindFunction(table,set,function,"runtimeStatus",logger,args -> {
            var engine=LoaderEngine.getInstance(); var runtime=engine==null ? null : engine.getRuntimeIfCreated();
            return new Object[]{new Gson().toJson(runtime==null ? Map.of("active",false,"owners",0,"pendingTasks",0,"workerThreads",0,"recording",false) : runtime.status())};
        });
        ReflectiveLuaBridgeBinder.bindFunction(table,set,function,"callJava",logger,args -> {
            if (args.size()<2 || !(args.get(0) instanceof String owner) || !(args.get(1) instanceof String name))
                throw new IllegalArgumentException("callJava requires owner, function and typed arguments");
            var engine=LoaderEngine.getInstance(); var runtime=engine==null ? null : engine.getRuntimeIfCreated();
            if (runtime==null) throw new IllegalStateException("No Java exports registered");
            Object result=runtime.call(owner,name,args.subList(2,args.size()));
            return new Object[]{result instanceof Number number ? number.doubleValue() : result};
        });
        ReflectiveLuaBridgeBinder.bindFunction(table,set,function,"recordPerformance",logger,args -> {
            if (args.size()!=2 || !(args.get(0) instanceof Number seconds) || !(args.get(1) instanceof Number mib)
                    || !Double.isFinite(seconds.doubleValue()) || !Double.isFinite(mib.doubleValue())
                    || seconds.doubleValue()<1 || seconds.doubleValue()>600 || mib.doubleValue()<1 || mib.doubleValue()>256)
                throw new IllegalArgumentException("recordPerformance(seconds 1..600, MiB 1..256)");
            var recording=LoaderEngine.getInstance().getRuntimeServices().record(java.time.Duration.ofSeconds(seconds.longValue()),mib.longValue()*1024*1024);
            return new Object[]{recording.destination().toString()};
        });
    }
    public static void attachIfReady(RuntimeServices runtime,FJLLogger logger) {
        if (!ReflectiveLuaBridgeBinder.isBound()) return;
        try {
            Class<?> lua=Class.forName("zombie.Lua.LuaManager",false,ClassLoader.getSystemClassLoader());
            Object env=lua.getField("env").get(null), platform=lua.getField("platform").get(null);
            Method get=env.getClass().getMethod("rawget",Object.class), set=env.getClass().getMethod("rawset",Object.class,Object.class);
            Object existing=get.invoke(env,"FJLRuntimeInternal");
            if (existing!=null && existing==lastTable.get() && runtime==lastRuntime) return;
            if (runtime==lastRuntime) runtime.resetSession();
            Object table=platform.getClass().getMethod("newTable").invoke(platform);
            set.invoke(env,"FJLRuntimeInternal",table);
            Method tableSet=table.getClass().getMethod("rawset",Object.class,Object.class);
            Class<?> function=Class.forName("se.krka.kahlua.vm.JavaFunction",false,ClassLoader.getSystemClassLoader());
            ReflectiveLuaBridgeBinder.bindFunction(table,tableSet,function,"tick",logger,args -> { runtime.tick(); return new Object[0]; });
            ReflectiveLuaBridgeBinder.bindFunction(table,tableSet,function,"event",logger,args -> {
                runtime.event((String) args.get(0),args.subList(1,args.size())); return new Object[0];
            });
            ReflectiveLuaBridgeBinder.bindFunction(table,tableSet,function,"reset",logger,args -> { runtime.resetSession(); return new Object[0]; });
            ReflectiveLuaBridgeBinder.bindFunction(table,tableSet,function,"receive",logger,args -> {
                return new Object[]{runtime.receive(args.get(0),(String) args.get(1))};
            });
            Object caller=lua.getField("caller").get(null), thread=lua.getField("thread").get(null);
            Method call=ReflectiveLuaBridgeBinder.findProtectedCall(caller.getClass());
            String source;
            try(var input=RuntimeLuaBridge.class.getResourceAsStream(RUNTIME_RESOURCE)) {
                if(input==null) throw new IllegalStateException("Bundled runtime Lua is missing");
                source=new String(input.readAllBytes(),java.nio.charset.StandardCharsets.UTF_8);
            }
            // Compile in this environment each time; PZ's filename cache belongs to its own Lua reset lifecycle.
            Object closure = compileRuntimeChunk(source, env, lua.getClassLoader());
            ReflectiveLuaBridgeBinder.verifyLuaCallResult(call.invoke(caller,thread,closure,new Object[0]));
            Method tableGet=table.getClass().getMethod("rawget",Object.class);
            Object configure=tableGet.invoke(table,"configure"), send=tableGet.invoke(table,"send");
            if (configure==null || send==null) throw new IllegalStateException("Runtime Lua failed to initialize");
            runtime.attach(new RuntimeServices.Host() {
                private void invoke(Object callable,Object... args) {
                    try { ReflectiveLuaBridgeBinder.verifyLuaCallResult(call.invoke(caller,thread,callable,args)); }
                    catch (ReflectiveOperationException failure) { throw new IllegalStateException("Runtime Lua call failed",failure); }
                }
                public void configure(boolean tick,boolean network,Set<String> events,boolean active) {
                    invoke(configure,tick,network,String.join("\n",events),active);
                }
                public void send(Object peer,String envelope) { invoke(send,peer,envelope); }
            });
            lastTable=new WeakReference<>(table); lastRuntime=runtime;
        } catch (Exception failure) { throw new IllegalStateException("Cannot bind FJL optional runtime",failure); }
    }

    static Object compileRuntimeChunk(String source, Object environment, ClassLoader gameLoader)
            throws ReflectiveOperationException {
        Class<?> compiler = Class.forName("se.krka.kahlua.luaj.compiler.LuaCompiler", false, gameLoader);
        Class<?> table = Class.forName("se.krka.kahlua.vm.KahluaTable", false, gameLoader);
        Class<?> origin;
        Method load;
        try {
            origin = Class.forName("se.krka.kahlua.vm.ChunkOrigin", false, gameLoader);
            load = compiler.getMethod("loadstring", String.class, String.class, table, origin);
        } catch (ClassNotFoundException | NoSuchMethodException legacyGame) {
            return compiler.getMethod("loadstring", String.class, String.class, table)
                    .invoke(null, source, RUNTIME_CHUNK, environment);
        }
        // Kahlua uses the filename to match callbacks when a Lua environment is rebuilt.
        Object sourceOrigin = origin.getConstructor(String.class, String.class, String.class)
                .newInstance(RUNTIME_CHUNK, RUNTIME_RESOURCE.substring(1), null);
        return load.invoke(null, source, RUNTIME_CHUNK, environment, sourceOrigin);
    }
}
