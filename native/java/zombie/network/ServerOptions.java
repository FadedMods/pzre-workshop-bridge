package zombie.network;

import zombie.config.BooleanConfigOption;

/** The stock safehouse server options consulted by inventory authorization. */
public final class ServerOptions {
    private static final ServerOptions instance = new ServerOptions();
    public final BooleanServerOption safehouseAllowLoot = new BooleanServerOption("SafehouseAllowLoot", true);

    private ServerOptions() {}

    public static ServerOptions getInstance() { return instance; }

    public Boolean getBoolean(String name) {
        return "SafehouseAllowLoot".equals(name) ? safehouseAllowLoot.getValue() : null;
    }

    public void putOption(String name, String value) {
        if (!"SafehouseAllowLoot".equals(name)) return;
        if (!"true".equalsIgnoreCase(value) && !"false".equalsIgnoreCase(value))
            throw new IllegalArgumentException("SafehouseAllowLoot requires a boolean value");
        safehouseAllowLoot.setValue(Boolean.parseBoolean(value));
    }

    public static final class BooleanServerOption extends BooleanConfigOption {
        private volatile boolean value;

        private BooleanServerOption(String name, boolean value) {
            super(name, value);
            this.value = value;
        }

        @Override public boolean getValue() { return value; }
        public void setValue(boolean value) { this.value = value; }
    }
}
