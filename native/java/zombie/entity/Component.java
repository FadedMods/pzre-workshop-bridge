package zombie.entity;

import java.util.Objects;

public abstract class Component {
    private final GameEntity owner;

    protected Component(GameEntity owner) { this.owner = Objects.requireNonNull(owner); }

    public final GameEntity getOwner() { return owner; }
}
