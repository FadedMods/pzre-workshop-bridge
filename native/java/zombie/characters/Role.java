package zombie.characters;

import java.util.EnumSet;
import java.util.HashSet;
import java.util.Objects;

public class Role {
    private final EnumSet<Capability> capabilities = EnumSet.noneOf(Capability.class);
    private final String name;
    private boolean readOnly;

    public Role(String name) {
        this.name = Objects.requireNonNull(name);
    }

    public String getName() { return name; }
    public boolean isReadOnly() { return readOnly; }
    public void setReadOnly() { readOnly = true; }

    public boolean hasCapability(Capability capability) {
        return capabilities.contains(capability);
    }

    public boolean addCapability(Capability capability) {
        return !readOnly && capabilities.add(capability);
    }

    public boolean removeCapability(Capability capability) {
        return !readOnly && capabilities.remove(capability);
    }

    public void cleanCapability() {
        if (!readOnly) capabilities.clear();
    }

    public HashSet<Capability> getCapabilities() { return new HashSet<>(capabilities); }
}
