package com.fadedmods.fjl.core.runtime;

import com.fadedmods.fjl.api.runtime.FJLRuntime;
import jdk.jfr.*;
import java.nio.file.*;
import java.time.Duration;

/** Referenced only after explicit record() activation. No recording or sampling in normal play. */
final class RuntimeRecorder implements FJLRuntime.Recording {
    @Name("fjl.Work") @Label("FJL owned work") @Category("FJL") @StackTrace(false)
    static final class Work extends Event { @Label("Owner") String owner; @Label("Operation") String operation; }
    @Name("fjl.TickInterval") @Label("PZ tick interval") @Category("FJL") @StackTrace(false)
    static final class TickInterval extends Event { @Timespan(Timespan.NANOSECONDS) long interval; }
    private long previousTick;
    private final Recording recording;
    private final Path destination;
    RuntimeRecorder(Path root,Duration duration,long maxBytes) throws Exception {
        if (duration.isNegative() || duration.isZero() || duration.compareTo(Duration.ofMinutes(10))>0
                || maxBytes<1024*1024 || maxBytes>256L*1024*1024) throw new IllegalArgumentException("Recording bounds: 1ns..10min, 1..256 MiB");
        Files.createDirectories(root);
        destination=root.resolve("fjl-"+java.util.UUID.randomUUID()+".jfr");
        recording=new Recording(Configuration.getConfiguration("default"));
        try {
            recording.enable(Work.class).withThreshold(Duration.ofMillis(1));
            recording.enable(TickInterval.class);
            recording.setMaxSize(maxBytes); recording.setMaxAge(duration); recording.setDuration(duration);
            recording.setDestination(destination); recording.start();
        } catch (Throwable failure) { recording.close(); throw failure; }
    }
    void measure(String owner,String operation,Runnable work) {
        if (recording.getState()!=RecordingState.RUNNING) { work.run(); return; }
        Work event=new Work(); event.owner=owner; event.operation=operation; event.begin();
        try { work.run(); } finally { event.end(); event.commit(); }
    }
    @Override public Path destination() { return destination; }
    boolean running() { return recording.getState()==RecordingState.RUNNING; }
    void tick() {
        long now=System.nanoTime();
        if(previousTick!=0) {var event=new TickInterval();event.interval=now-previousTick;event.commit();}
        previousTick=now;
    }
    @Override public void close() {
        if (recording.getState()==RecordingState.RUNNING) recording.stop();
        recording.close();
    }
}
