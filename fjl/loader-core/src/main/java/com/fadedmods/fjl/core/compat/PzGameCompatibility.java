package com.fadedmods.fjl.core.compat;

import com.fadedmods.fjl.api.FJLEnvironment;
import com.fadedmods.fjl.api.game.FJLGameCompatibility;
import com.fadedmods.fjl.transform.compat.GameCompatibilityPlan;
import com.fadedmods.fjl.transform.compat.GameCompatibilityPlan.Member;
import org.objectweb.asm.Opcodes;

import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.util.HashSet;
import java.util.List;
import java.util.Objects;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ConcurrentMap;

/** Resolves elected public game members on first use, after startup hook publication. */
public final class PzGameCompatibility implements FJLGameCompatibility {
    private final GameCompatibilityPlan plan;
    private final ClassLoader gameLoader;
    private final Set<String> capabilities;
    private final ConcurrentMap<Member, MethodHandle> handles = new ConcurrentHashMap<>();

    public PzGameCompatibility(GameCompatibilityPlan plan, ClassLoader gameLoader, FJLEnvironment side) {
        this.plan = plan;
        this.gameLoader = gameLoader;
        Set<String> available = new HashSet<>();
        for (PlayerScope scope : plan.players().keySet()) {
            if (scope != PlayerScope.SERVER || side == FJLEnvironment.SERVER) available.add(scope.capability());
        }
        if (plan.luaSource() != null) available.add(LUA_SOURCE);
        capabilities = Set.copyOf(available);
    }

    @Override
    public Set<String> getCapabilities() {
        return capabilities;
    }

    @Override
    public List<?> getPlayers(PlayerScope scope) {
        require(Objects.requireNonNull(scope).capability());
        try {
            List<?> players = (List<?>) handle(plan.players().get(scope)).invoke();
            return players.stream().filter(Objects::nonNull).toList();
        } catch (RuntimeException | Error failure) {
            throw failure;
        } catch (Throwable failure) {
            throw new IllegalStateException("Unable to read " + scope.capability(), failure);
        }
    }

    @Override
    public LuaSource getLuaSource(Object prototype) {
        require(LUA_SOURCE);
        var source = plan.luaSource();
        MethodHandle fromPrototype = handle(source.origin() == null ? source.file() : source.origin());
        if (!fromPrototype.type().parameterType(0).isInstance(prototype)) {
            throw new IllegalArgumentException("Expected a game Kahlua Prototype");
        }
        try {
            Object origin = source.origin() == null ? prototype : fromPrototype.invoke(prototype);
            return origin == null ? new LuaSource(null, null)
                    : new LuaSource((String) handle(source.file()).invoke(origin), (String) handle(source.filename()).invoke(origin));
        } catch (RuntimeException | Error failure) {
            throw failure;
        } catch (Throwable failure) {
            throw new IllegalStateException("Unable to read " + LUA_SOURCE, failure);
        }
    }

    private void require(String capability) {
        if (!supports(capability)) throw new UnsupportedOperationException("Game capability unavailable: " + capability);
    }

    private MethodHandle handle(Member member) {
        return handles.computeIfAbsent(member, key -> {
            try {
                Class<?> owner = Class.forName(key.owner().replace('/', '.'), false, gameLoader);
                var lookup = MethodHandles.publicLookup();
                if (key.opcode() == Opcodes.GETFIELD) {
                    var type = MethodType.fromMethodDescriptorString("()" + key.descriptor(), gameLoader);
                    return lookup.findGetter(owner, key.name(), type.returnType());
                }
                var type = MethodType.fromMethodDescriptorString(key.descriptor(), gameLoader);
                return key.opcode() == Opcodes.INVOKESTATIC ? lookup.findStatic(owner, key.name(), type)
                        : lookup.findVirtual(owner, key.name(), type);
            } catch (ReflectiveOperationException failure) {
                throw new IllegalStateException("Game binding no longer resolves: " + key.owner() + "#" + key.name(), failure);
            }
        });
    }
}
