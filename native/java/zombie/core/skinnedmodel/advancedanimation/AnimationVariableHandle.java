package zombie.core.skinnedmodel.advancedanimation;

import java.util.Locale;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicInteger;

public final class AnimationVariableHandle {
    private static final ConcurrentHashMap<String, AnimationVariableHandle> handles = new ConcurrentHashMap<>();
    private static final AtomicInteger nextIndex = new AtomicInteger();
    private final String name;
    private final int index;

    private AnimationVariableHandle(String name) {
        this.name = name;
        index = nextIndex.getAndIncrement();
    }

    public static AnimationVariableHandle alloc(String name) {
        if (name == null || name.isBlank()) return null;
        return handles.computeIfAbsent(name.trim().toLowerCase(Locale.ROOT), AnimationVariableHandle::new);
    }

    public static boolean equals(AnimationVariableHandle left, AnimationVariableHandle right) { return left == right; }
    public boolean equals(AnimationVariableHandle other) { return this == other; }
    public String getVariableName() { return name; }
    public int getVariableIndex() { return index; }
    @Override public String toString() { return name; }
}
