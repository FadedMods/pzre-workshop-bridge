package zombie;

/** Bridge-provided stock update scheduler for the PZ:RE fork. */
public final class MovingObjectUpdateScheduler {
    private final MovingObjectUpdateSchedulerUpdateBucket[] simulationLevels =
        new MovingObjectUpdateSchedulerUpdateBucket[0];
    public static final MovingObjectUpdateScheduler instance = new MovingObjectUpdateScheduler();

    private long frameCounter;
    private boolean enabled = true;

    private MovingObjectUpdateScheduler() {
    }

    public long getFrameCounter() { return frameCounter; }
    public void setFrameCounter(long frameCounter) { this.frameCounter = frameCounter; }
    public boolean isEnabled() { return enabled; }
    public void setEnabled(boolean enabled) { this.enabled = enabled; }
    public void update() { frameCounter++; }

    public zombie.UpdateSchedulerSimulationLevel getUpdateSchedulerSimulationLevelForObject(zombie.iso.IsoMovingObject p0, float p1) { return null; }
    public void postupdate() {  }
}
