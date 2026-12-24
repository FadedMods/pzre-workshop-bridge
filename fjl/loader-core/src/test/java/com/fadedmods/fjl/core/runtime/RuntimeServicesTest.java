package com.fadedmods.fjl.core.runtime;

import com.fadedmods.fjl.api.runtime.*;
import com.fadedmods.fjl.core.log.FJLLoggerImpl;
import org.junit.jupiter.api.*;
import org.junit.jupiter.api.io.TempDir;
import java.nio.file.Path;
import java.time.Duration;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.*;
import static org.junit.jupiter.api.Assertions.*;

class RuntimeServicesTest {
    @TempDir Path home;
    RuntimeServices runtime;
    boolean ticks, network, active;
    Set<String> hooks;
    @BeforeEach void start() {
        runtime=new RuntimeServices(FJLLoggerImpl.bootstrap(false),home,false);
        runtime.attach(new RuntimeServices.Host() {
            public void configure(boolean t,boolean n,Set<String> e,boolean a) { ticks=t;network=n;hooks=e;active=a; }
            public void send(Object peer,String packet) {}
        });
    }
    @AfterEach void stop() { runtime.close(); }
    @Test void idleRuntimeInstallsNoHooksOrWorkers() {
        assertFalse(ticks); assertFalse(network); assertFalse(active); assertTrue(hooks.isEmpty());
        for(int i=0;i<1000;i++) runtime.tick();
        assertEquals(0,runtime.status().get("workerThreads"));
        var scope=runtime.owner("sample"); assertFalse(ticks); assertFalse(network);
        scope.close(); assertFalse(active);
    }
    @Test void queuesAreBoundedFairAndIsolateFailures() {
        var a=runtime.owner("a"); var b=runtime.owner("b"); AtomicInteger ac=new AtomicInteger(),bc=new AtomicInteger();
        for(int i=0;i<256;i++) assertTrue(a.submit(ac::incrementAndGet));
        assertFalse(a.submit(ac::incrementAndGet));
        assertTrue(b.submit(() -> {throw new IllegalStateException("fixture");}));
        assertTrue(b.submit(bc::incrementAndGet));
        for(int i=0;i<100 && bc.get()==0;i++) runtime.tick();
        assertEquals(1,bc.get()); assertTrue(ac.get()<=256);
        for(int i=0;i<100;i++) runtime.tick();
        assertEquals(256,ac.get()); assertEquals(0,runtime.status().get("pendingTasks"));
        a.close(); b.close(); assertFalse(ticks);
    }
    @Test void resetCancelsQueuesIndicesAndOldStores() throws Exception {
        var owner=runtime.owner("fixture"); AtomicInteger count=new AtomicInteger(); owner.submit(count::incrementAndGet);
        var index=owner.<String>spatialIndex(10,100); index.put(1,0,0,0,"old");
        var store=owner.worldStore("world-a"); store.write("state",1,new byte[]{1});
        runtime.resetSession(); runtime.tick();
        assertEquals(0,count.get()); assertEquals(0,index.size());
        assertThrows(IllegalStateException.class,() -> store.read("state",1,Map.of()));
        assertArrayEquals(new byte[]{1},owner.worldStore("world-a").read("state",1,Map.of()).orElseThrow());
        assertTrue(owner.worldStore("world-b").read("state",1,Map.of()).isEmpty());
    }
    @Test void cancelledComputationCannotLeakIntoNextWorld() throws Exception {
        var owner=runtime.owner("fixture"); CountDownLatch started=new CountDownLatch(1), release=new CountDownLatch(1), finished=new CountDownLatch(1);
        AtomicInteger result=new AtomicInteger();
        assertTrue(owner.compute(() -> { started.countDown(); try { release.await(); } catch(InterruptedException ignored) {} finally { finished.countDown(); } return 42; },result::set));
        assertTrue(started.await(5,TimeUnit.SECONDS)); runtime.resetSession(); release.countDown();
        assertTrue(finished.await(5,TimeUnit.SECONDS)); runtime.tick(); assertEquals(0,result.get());
    }
    @Test void completionRunsOnGameThread() throws Exception {
        var owner=runtime.owner("fixture"); CountDownLatch computed=new CountDownLatch(1); AtomicReference<Thread> thread=new AtomicReference<>();
        assertTrue(owner.compute(() -> {computed.countDown(); return 7;}, value -> {assertEquals(7,value);thread.set(Thread.currentThread());}));
        assertTrue(computed.await(5,TimeUnit.SECONDS));
        long until=System.nanoTime()+TimeUnit.SECONDS.toNanos(5);
        while(thread.get()==null && System.nanoTime()<until) {runtime.tick(); Thread.sleep(1);}
        assertEquals(Thread.currentThread(),thread.get());
    }
    @Test void typedExportsEventsAndOwnerCleanup() {
        var owner=runtime.owner("fixture");
        owner.export("doubleValue",List.of(FJLRuntime.ValueType.NUMBER),args -> ((Number)args.get(0)).doubleValue()*2);
        assertEquals(6.0,runtime.call("fixture","doubleValue",List.of(3.0)));
        assertThrows(IllegalArgumentException.class,() -> runtime.call("fixture","doubleValue",List.of("3")));
        assertThrows(IllegalArgumentException.class,() -> runtime.call("fixture","doubleValue",List.of(Double.NaN)));
        AtomicInteger saves=new AtomicInteger(); var reg=owner.on("OnSave",args -> saves.incrementAndGet());
        runtime.event("OnSave",List.of()); assertEquals(1,saves.get()); reg.close(); assertTrue(hooks.isEmpty());
        for(int i=0;i<20;i++) owner.channel("test",1,Map.of(),peer -> true,(peer,data)->{}).close();
        owner.close(); assertThrows(IllegalArgumentException.class,() -> runtime.call("fixture","doubleValue",List.of(3)));
        assertFalse(network); assertFalse(active);
    }
    @Test void recordingIsExplicitAndContainsOwnedWork() throws Exception {
        var owner=runtime.owner("fixture");
        var record=runtime.record(Duration.ofSeconds(30),4*1024*1024);
        owner.submit(() -> {try {Thread.sleep(5);} catch(InterruptedException e) {throw new RuntimeException(e);}});
        runtime.tick(); record.close();
        assertTrue(java.nio.file.Files.size(record.destination())>0);
        assertTrue(jdk.jfr.consumer.RecordingFile.readAllEvents(record.destination()).stream()
            .anyMatch(e -> e.getEventType().getName().equals("fjl.Work") && e.getString("owner").equals("fixture")));
        assertEquals(false,runtime.status().get("recording"));
    }
}
