package zombie.config;

import java.util.Objects;

public abstract class ConfigOption {
    private final String name;

    protected ConfigOption(String name) {
        this.name = Objects.requireNonNull(name);
    }

    public String getName() { return name; }
    public abstract String getType();
    public abstract Object getValueAsObject();
    public String getValueAsString() { return String.valueOf(getValueAsObject()); }

    public interface ConfigOptionOnChangeCallback {
        void onChanged(zombie.config.ConfigOption p0);
    }
}
