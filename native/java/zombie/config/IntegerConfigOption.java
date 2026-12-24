package zombie.config;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class IntegerConfigOption extends zombie.config.ConfigOption {
    protected int value;
    protected int defaultValue;
    protected int min;
    protected int max;
    public IntegerConfigOption(java.lang.String p0, int p1, int p2, int p3) { super(null); }
    public IntegerConfigOption(java.lang.String p0, int p1, int p2, int p3, zombie.config.ConfigOption.ConfigOptionOnChangeCallback p4) { super(null); }
    public java.lang.String getType() { return null; }
    public void resetToDefault() {  }
    public double getMin() { return 0; }
    public double getMax() { return 0; }
    public void setDefaultToCurrentValue() {  }
    public void parse(java.lang.String p0) {  }
    public java.lang.String getValueAsString() { return null; }
    public void setValueFromObject(java.lang.Object p0) {  }
    public java.lang.Object getValueAsObject() { return null; }
    public boolean isValidString(java.lang.String p0) { return false; }
    public void setValue(int p0) {  }
    public int getValue() { return 0; }
    public int getDefaultValue() { return 0; }
    public java.lang.String getTooltip() { return null; }
    public zombie.config.ConfigOption makeCopy() { return null; }
}
