package zombie.config;

public class BooleanConfigOption extends ConfigOption {
    private final boolean initialValue;
    private boolean value;

    public BooleanConfigOption(String name, boolean value) {
        super(name);
        initialValue = value;
        this.value = value;
    }

    public boolean getValue() { return value; }
    public void setValue(boolean value) { this.value = value; }
    public void resetToDefault() { value = initialValue; }
    @Override public String getType() { return "boolean"; }
    @Override public Object getValueAsObject() { return getValue(); }
}
