package zombie.core.skinnedmodel.advancedanimation;

import com.google.gson.JsonParser;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;

/** Read-only view of animation states in the native graph selected at launch. */
public final class AdvancedAnimator {
    private static volatile AdvancedAnimator player = new AdvancedAnimator(Set.of());
    private final Set<String> states;

    private AdvancedAnimator(Set<String> states) { this.states = states; }

    public static AdvancedAnimator playerGraph() { return player; }

    public static void setBridgePlayerGraph(Path graph) {
        var states = new HashSet<String>();
        if (Files.isRegularFile(graph)) {
            try (var reader = Files.newBufferedReader(graph)) {
                var animations = JsonParser.parseReader(reader).getAsJsonObject().getAsJsonArray("anims");
                for (var state : animations)
                    states.add(state.getAsJsonObject().get("name").getAsString().toLowerCase(Locale.ROOT));
            } catch (IOException | RuntimeException invalid) {
                states.clear();
                System.err.println("Could not read the native player animation graph: " + invalid.getMessage());
            }
        }
        player = new AdvancedAnimator(Set.copyOf(states));
    }

    public boolean containsState(String name) {
        return name != null && states.contains(name.toLowerCase(Locale.ROOT));
    }

    public zombie.core.skinnedmodel.advancedanimation.AnimLayer getRootLayer() { return null; }
}
