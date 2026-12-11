package pzre.bridge;

import com.fadedmods.fjl.api.game.FJLGameCompatibility;
import java.util.List;
import java.util.Set;
import se.krka.kahlua.vm.Prototype;

/** Supplies the FJL game-compatibility service plugins request at startup. */
public final class BridgeGameCompatibility implements FJLGameCompatibility {
    @Override public Set<String> getCapabilities() {
        return Set.of(LUA_SOURCE);
    }

    @Override public List<?> getPlayers(PlayerScope scope) {
        return List.of();
    }

    @Override public LuaSource getLuaSource(Object value) {
        if (value instanceof Prototype prototype && prototype.filename != null)
            return new LuaSource(prototype.filename, prototype.filename);
        return new LuaSource("", "");
    }
}
