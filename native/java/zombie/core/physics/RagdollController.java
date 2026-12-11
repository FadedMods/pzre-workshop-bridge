package zombie.core.physics;

import java.util.Objects;
import zombie.characters.IsoGameCharacter;

/** Java handle for the live actor pose simulation. */
public final class RagdollController {
    private final IsoGameCharacter character;
    private boolean active = true;
    private boolean sleeping;
    private boolean bodyAtRest;
    private float elapsedSeconds;

    public RagdollController(IsoGameCharacter character) { this.character = Objects.requireNonNull(character); }

    public IsoGameCharacter getGameCharacterObject() { return character; }
    public boolean isSimulationActive() { return active; }
    public boolean isSimulationSleeping() { return active && sleeping; }

    /** Set only after the renderer has accepted this frame's simulated pose. */
    public void acceptNativePose(boolean sleeping) { bodyAtRest = sleeping; }

    public void postUpdate(float seconds) {
        if (!active || !Float.isFinite(seconds) || seconds < 0.f) return;
        elapsedSeconds += seconds;
        sleeping = bodyAtRest;
    }

    public float getSimulationTimeSeconds() { return elapsedSeconds; }

    public void onReleased() { active = false; }
}
