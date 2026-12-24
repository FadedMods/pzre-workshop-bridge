package com.fadedmods.fjl.api.game;

import java.util.List;
import java.util.Set;

/** Build-independent, read-only access to supported Project Zomboid operations. */
public interface FJLGameCompatibility {
    String LUA_SOURCE = "lua.source";

    enum PlayerScope {
        LOCAL("players.local"), ONLINE("players.online"), SERVER("players.server");

        private final String capability;

        PlayerScope(String capability) {
            this.capability = capability;
        }

        public String capability() {
            return capability;
        }
    }

    /** Short file name and full source path reported by the game's Lua compiler. Either can be null. */
    record LuaSource(String file, String filename) {}

    /** Returns the operations available on this game build and launch side. */
    Set<String> getCapabilities();

    default boolean supports(String capability) {
        return capability != null && getCapabilities().contains(capability);
    }

    /**
     * Returns an immutable snapshot of occupied player slots, with game player objects as elements.
     * Call on the game thread once the relevant local world or network session is ready.
     * SERVER is available on dedicated and cooperative servers.
     * @throws UnsupportedOperationException if this scope is unavailable
     */
    List<?> getPlayers(PlayerScope scope);

    /**
     * Reads source metadata from a Kahlua Prototype object supplied by the game.
     * @throws UnsupportedOperationException if Lua source metadata is unavailable
     * @throws IllegalArgumentException if the supplied object is not a game Prototype
     */
    LuaSource getLuaSource(Object prototype);
}
