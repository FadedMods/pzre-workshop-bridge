package com.fadedmods.fjl.core.runtime;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.runtime.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.time.Duration;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.*;

/** Created only on explicit service acquisition. No game classes, hooks, worker or recorder at construction. */
public final class RuntimeServices implements FJLRuntime, AutoCloseable {
    public interface Host {
        void configure(boolean tick, boolean network, Set<String> events, boolean active);
        void send(Object peer, String envelope);
    }
    private static final Set<String> EVENTS=Set.of("OnGameStart","OnServerStarted","OnSave","OnMainMenuEnter",
            "OnDisconnect","EveryOneMinute","LoadGridsquare","OnObjectAdded","OnObjectAboutToBeRemoved");
    private final FJLLogger logger;
    private final Path home;
    private final Thread bootstrapThread=Thread.currentThread();
    private Thread gameThread;
    private Host host;
    private final Map<String,Scope> owners=new LinkedHashMap<>();
    private volatile List<Scope> dispatch=List.of();
    private final ChannelRouter channels;
    private ThreadPoolExecutor workers;
    private RuntimeRecorder recorder;
    private long session;
    private volatile int pending;
    private boolean closed;
    private int roundRobin;

    public RuntimeServices(FJLLogger logger,Path home,boolean server) {
        this.logger=logger; this.home=home;
        channels=new ChannelRouter(server,this::checkThread,this::refresh,
                (peer,envelope) -> { if (host==null) throw new IllegalStateException("Lua bridge is not ready"); host.send(peer,envelope); },
                () -> System.nanoTime()/1_000_000);
    }
    public void checkThread() {
        if (closed) throw new IllegalStateException("Runtime closed");
        if (Thread.currentThread()!=(gameThread==null ? bootstrapThread : gameThread))
            throw new IllegalStateException("Operation must run on the PZ game thread");
    }
    public void attach(Host host) {
        if (gameThread!=null && gameThread!=Thread.currentThread()) throw new IllegalStateException("Lua bridge changed threads");
        gameThread=Thread.currentThread(); this.host=host; refresh();
    }
    private void refresh() {
        if (host==null) return;
        Set<String> events=new TreeSet<>(); boolean tick=recorder!=null;
        for (Scope owner:dispatch) { tick |= owner.tasks; events.addAll(owner.events.keySet()); }
        host.configure(tick,channels.size()>0,events,!owners.isEmpty() || recorder!=null);
    }
    @Override public Owner owner(String id) {
        checkThread();
        if (id==null || !id.matches("[a-z0-9][a-z0-9_.-]{0,95}")) throw new IllegalArgumentException("Invalid owner ID");
        Scope found=owners.get(id); if (found!=null) return found;
        if (owners.size()>=128) throw new IllegalStateException("Runtime owner limit reached");
        Scope scope=new Scope(id); owners.put(id,scope); dispatch=List.copyOf(owners.values()); refresh(); return scope;
    }
    public void releaseOwner(String id) { Scope scope=owners.get(id); if (scope!=null) scope.close(); }
    @Override public boolean hasCapability(String name) {
        return Set.of("tasks.v1","lua-exports.v1","events.v1","spatial.v1","channels.v1","world-store.v1","recording.v1").contains(name);
    }
    @Override public Map<String,Object> status() {
        checkThread(); return Map.of("active",true,"owners",owners.size(),"pendingTasks",pending,"channels",channels.size(),
                "workerThreads",workers==null ? 0 : workers.getPoolSize(),"recording",recorder!=null && recorder.running());
    }
    @Override public Recording record(Duration duration,long maxBytes) {
        checkThread(); if (recorder!=null) recorder.close();
        try { recorder=new RuntimeRecorder(home.resolve("recordings"),duration,maxBytes); }
        catch (Exception | LinkageError failure) { recorder=null; refresh(); throw new IllegalStateException("Recording unavailable: "+failure.getMessage(),failure); }
        RuntimeRecorder selected=recorder; refresh();
        return new Recording() {
            public Path destination() { return selected.destination(); }
            public void close() { checkThread(); selected.close(); if (recorder==selected) { recorder=null; refresh(); } }
        };
    }
    public void tick() {
        if (recorder!=null && !recorder.running()) { recorder.close(); recorder=null; refresh(); }
        if (recorder!=null) recorder.tick();
        if (pending==0) return; // Idle opted-in scheduler allocates nothing and does not read the clock.
        checkThread(); long start=System.nanoTime(); int count=0,empty=0;
        List<Scope> current=dispatch;
        while (!current.isEmpty() && count<64 && empty<current.size() && System.nanoTime()-start<2_000_000) {
            Scope owner=current.get(Math.floorMod(roundRobin++,current.size())); Runnable task;
            synchronized (this) { task=owner.queue.poll(); if (task!=null) pending--; }
            if (task==null) { empty++; continue; }
            empty=0; count++; invoke(owner.id,"task",task);
        }
    }
    private void invoke(String owner,String operation,Runnable work) {
        try { if (recorder==null) work.run(); else recorder.measure(owner,operation,work); }
        catch (Throwable failure) { logger.error("FJL runtime "+operation+" failed for "+owner,failure); }
    }
    public void event(String name,List<Object> arguments) {
        checkThread();
        for (Scope scope:dispatch) {
            var callbacks=scope.events.get(name); if (callbacks==null) continue;
            for (Consumer<List<Object>> callback:List.copyOf(callbacks)) invoke(scope.id,name,() -> callback.accept(arguments));
        }
    }
    public Object call(String owner,String function,List<Object> args) {
        checkThread(); Scope scope=owners.get(owner); Export export=scope==null ? null : scope.exports.get(function);
        if (export==null) throw new IllegalArgumentException("Unknown Java export: "+owner+"."+function);
        if (args.size()!=export.arguments.size()) throw new IllegalArgumentException("Export argument count differs");
        for (int i=0;i<args.size();i++) if (!matches(export.arguments.get(i),args.get(i))) throw new IllegalArgumentException("Invalid export argument "+i);
        Object result;
        if (recorder==null) result=export.function.apply(List.copyOf(args));
        else { Object[] output=new Object[1]; recorder.measure(owner,"export:"+function,() -> output[0]=export.function.apply(List.copyOf(args))); result=output[0]; }
        if (result!=null && !(result instanceof String || result instanceof Boolean || result instanceof Number))
            throw new IllegalStateException("Exports must return scalar values");
        if (result instanceof Number number && !Double.isFinite(number.doubleValue()) || result instanceof String text && text.length()>65536)
            throw new IllegalStateException("Export returned an invalid scalar value");
        return result;
    }
    private static boolean matches(ValueType type,Object value) {
        return switch(type) {
            case STRING -> value instanceof String text && text.length()<=65536;
            case BOOLEAN -> value instanceof Boolean;
            case NUMBER -> value instanceof Number number && Double.isFinite(number.doubleValue());
        };
    }
    public boolean receive(Object peer,String envelope) { return channels.receive(peer,envelope); }
    public void resetSession() {
        checkThread();
        synchronized (this) {
            session++;
            for (Scope scope:dispatch) {
                scope.queue.clear(); List.copyOf(scope.futures).forEach(f -> f.cancel(true)); scope.futures.clear();
                scope.indices.forEach(FJLSpatialIndex::clear);
            }
            pending=0;
        }
        channels.reset();
    }
    private record Export(List<ValueType> arguments,Function<List<Object>,Object> function) {}
    private final class Scope implements Owner {
        final String id;
        final ArrayDeque<Runnable> queue=new ArrayDeque<>();
        final Map<String,List<Consumer<List<Object>>>> events=new LinkedHashMap<>();
        final Map<String,Export> exports=new LinkedHashMap<>();
        final List<FJLSpatialIndex<?>> indices=new ArrayList<>();
        final List<FJLChannel> ownedChannels=new ArrayList<>();
        final Set<Future<?>> futures=new HashSet<>();
        volatile boolean disposed, tasks;
        Scope(String id) { this.id=id; }
        void check() { checkThread(); if (disposed) throw new IllegalStateException("Owner closed"); }
        public String id() { return id; }
        void enableTasks() { if (!tasks) { check(); tasks=true; refresh(); } }
        public boolean submit(Runnable task) {
            Objects.requireNonNull(task); enableTasks();
            synchronized (RuntimeServices.this) {
                if (disposed || closed) return false;
                if (queue.size()>=256 || pending>=4096) return false;
                queue.add(task); pending++; return true;
            }
        }
        public <T> boolean compute(Supplier<T> work,Consumer<T> completion) {
            check(); Objects.requireNonNull(work); Objects.requireNonNull(completion); enableTasks();
            synchronized (RuntimeServices.this) {
                if (futures.size()>=32) return false;
                if (workers==null) { workers=new ThreadPoolExecutor(1,2,30,TimeUnit.SECONDS,new ArrayBlockingQueue<>(128),
                        runnable -> { Thread t=new Thread(runnable,"fjl-snapshot-worker"); t.setDaemon(true); return t; },new ThreadPoolExecutor.AbortPolicy());
                    workers.allowCoreThreadTimeOut(true); }
                long expected=session;
                FutureTask<T> future=new FutureTask<>(work::get) {
                    @Override protected void done() {
                        synchronized (RuntimeServices.this) {
                            futures.remove(this);
                            if (isCancelled() || disposed || expected!=session || closed) return;
                            try {
                                T result=get();
                                if (!submit(() -> { if (expected==session && !disposed) completion.accept(result); }))
                                    logger.warn("FJL completion queue full for "+id);
                            } catch (Exception failure) { logger.error("FJL snapshot computation failed for "+id,failure); }
                        }
                    }
                };
                futures.add(future);
                try { workers.execute(future); return true; }
                catch (RejectedExecutionException full) { futures.remove(future); return false; }
            }
        }
        public Registration on(String event,Consumer<List<Object>> callback) {
            check(); if (!EVENTS.contains(event)) throw new IllegalArgumentException("Unsupported game event: "+event);
            var list=events.computeIfAbsent(event,ignored -> new ArrayList<>());
            if (list.size()>=32) throw new IllegalStateException("Event callback limit reached");
            list.add(Objects.requireNonNull(callback)); refresh();
            return () -> { check(); list.remove(callback); if (list.isEmpty()) events.remove(event); refresh(); };
        }
        public Registration export(String name,List<ValueType> arguments,Function<List<Object>,Object> function) {
            check(); if (!name.matches("[A-Za-z][A-Za-z0-9_]{0,63}") || exports.size()>=64 || exports.containsKey(name) || arguments.size()>12)
                throw new IllegalArgumentException("Invalid, duplicate or excessive export");
            Export export=new Export(List.copyOf(arguments),Objects.requireNonNull(function)); exports.put(name,export);
            return () -> { check(); exports.remove(name,export); };
        }
        public <T> FJLSpatialIndex<T> spatialIndex(int cellSize,int capacity) {
            check(); if (indices.size()>=8) throw new IllegalStateException("Index limit reached");
            var index=new SpatialIndex<T>(cellSize,capacity,this::check); indices.add(index); return index;
        }
        public FJLWorldStore worldStore(String worldKey) {
            check(); if (worldKey==null || worldKey.isBlank() || worldKey.length()>1024) throw new IllegalArgumentException("Invalid world key");
            String key=HexFormat.of().formatHex(VersionedDataStore.digest(worldKey.getBytes(StandardCharsets.UTF_8)));
            long expected=session;
            return new VersionedDataStore(home.resolve("worlds").resolve(key).resolve(id),() -> {
                check(); if (expected!=session) throw new IllegalStateException("World session ended; acquire a new store");
            });
        }
        public FJLChannel channel(String name,int version,Map<String,ValueType> fields,Predicate<Object> authorize,BiConsumer<Object,Map<String,Object>> receiver) {
            check(); if (ownedChannels.size()>=16) throw new IllegalStateException("Owner channel limit reached");
            FJLChannel channel=channels.open(id+"."+name,version,fields,authorize,(peer,payload) -> invoke(id,"channel:"+name,() -> receiver.accept(peer,payload)));
            FJLChannel wrapper=new FJLChannel() {
                public void negotiate(Object peer) { check(); channel.negotiate(peer); }
                public boolean isReady(Object peer) { check(); return channel.isReady(peer); }
                public boolean send(Object peer,Map<String,Object> data) { check(); return channel.send(peer,data); }
                public void forget(Object peer) { check(); channel.forget(peer); }
                public void close() { checkThread(); channel.close(); ownedChannels.remove(this); }
            };
            ownedChannels.add(wrapper); return wrapper;
        }
        public void close() {
            checkThread(); if (disposed) return;
            synchronized (RuntimeServices.this) {
                pending-=queue.size(); queue.clear();
                for (Future<?> future:List.copyOf(futures)) future.cancel(true);
                futures.clear(); indices.forEach(FJLSpatialIndex::clear); indices.clear();
                disposed=true;
            }
            List.copyOf(ownedChannels).forEach(FJLChannel::close); ownedChannels.clear(); events.clear(); exports.clear();
            owners.remove(id,this); dispatch=List.copyOf(owners.values()); refresh();
        }
    }
    @Override public void close() {
        // Shutdown may be on the JVM shutdown thread; no game callbacks are invoked here.
        synchronized (this) {
            closed=true; session++; pending=0;
            for (Scope scope:dispatch) { scope.disposed=true; scope.queue.clear(); }
            if (workers!=null) workers.shutdownNow();
            if (recorder!=null) recorder.close();
        }
    }
}
