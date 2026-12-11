package bridgeprobe.survivors;

import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.api.runtime.FJLRuntime.ValueType;
import java.util.List;
import java.util.Locale;
import pzre.bridge.NativeSurvivors;

public final class NativeSurvivorPlugin implements FJLPlugin {
    private NativeSurvivors.Actor previous;
    private long enteredWith;

    @Override
    public void onLoad(FJLContext context) {
        var runtime = context.getRuntime();
        runtime.on("OnGameStart", args -> {
            var roster = NativeSurvivors.all();
            enteredWith = roster.isEmpty() ? 0 : roster.get(0).id();
            if (previous != null && enteredWith != 0) {
                try {
                    previous.state();
                    throw new AssertionError("The previous world could still read a survivor");
                } catch (IllegalStateException expected) {
                    System.out.println("Java survivor probe retired the old-world handle");
                }
            }
        });
        runtime.export("spawn", List.of(ValueType.NUMBER, ValueType.NUMBER), args -> {
            if (!NativeSurvivors.all().isEmpty()) throw new IllegalStateException("Unexpected existing survivor");
            previous = NativeSurvivors.spawn(number(args, 0), number(args, 1));
            return previous.id();
        });
        runtime.export("move", List.of(ValueType.NUMBER, ValueType.NUMBER), args -> {
            var actor = NativeSurvivors.all().get(0);
            return actor.setEndurance(0.41f) && actor.moveTo(number(args, 0), number(args, 1));
        });
        runtime.export("state", List.of(), args -> state());
    }

    private static float number(List<Object> args, int index) {
        return ((Number) args.get(index)).floatValue();
    }

    private String state() {
        var actors = NativeSurvivors.all();
        if (actors.isEmpty()) return "pending";
        if (actors.size() != 1) throw new IllegalStateException("Survivor duplicated");
        var actor = actors.get(0);
        var state = actor.state();
        if (state.dead() || state.z() != 0) throw new IllegalStateException("Invalid native actor");
        return String.format(Locale.ROOT, "%d|%.3f|%.3f|%.3f|%d|%d|%d", actor.id(), state.x(), state.y(),
                state.endurance(), state.active() ? 1 : 0, NativeSurvivors.drawSubmissions(), enteredWith);
    }
}
