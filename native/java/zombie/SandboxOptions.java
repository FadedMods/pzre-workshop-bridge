package zombie;

import java.util.concurrent.ConcurrentHashMap;
import pzre.bridge.NativeSandbox;
import zombie.config.BooleanConfigOption;
import zombie.config.ConfigOption;

public class SandboxOptions {
    public static final SandboxOptions instance = new SandboxOptions();
    public final ZombieConfig zombieConfig = new ZombieConfig();
    public final EnumSandboxOption zombies = new EnumSandboxOption("Zombies", 4);
    public final EnumSandboxOption distribution = new EnumSandboxOption("Distribution", 1);
    private final ConcurrentHashMap<String, SandboxOption> options = new ConcurrentHashMap<>();

    public static final class ZombieConfig {
        public final DoubleSandboxOption populationStartMultiplier =
            new DoubleSandboxOption("ZombieConfig.PopulationStartMultiplier", 1);
        public final DoubleSandboxOption populationMultiplier =
            new DoubleSandboxOption("ZombieConfig.PopulationMultiplier", 0.65f);
        public final DoubleSandboxOption populationPeakMultiplier =
            new DoubleSandboxOption("ZombieConfig.PopulationPeakMultiplier", 1.5);
        public final IntegerSandboxOption populationPeakDay =
            new IntegerSandboxOption("ZombieConfig.PopulationPeakDay", 28);
        public final DoubleSandboxOption respawnHours =
            new DoubleSandboxOption("ZombieConfig.RespawnHours", 72);
        public final DoubleSandboxOption respawnUnseenHours =
            new DoubleSandboxOption("ZombieConfig.RespawnUnseenHours", 16);
        public final DoubleSandboxOption respawnMultiplier =
            new DoubleSandboxOption("ZombieConfig.RespawnMultiplier", 0.1);
        public final DoubleSandboxOption redistributeHours =
            new DoubleSandboxOption("ZombieConfig.RedistributeHours", 12);
    }

    public static final class DoubleSandboxOption extends ConfigOption implements SandboxOption {
        private final double initialValue;

        private DoubleSandboxOption(String name, double initialValue) {
            super(name);
            this.initialValue = initialValue;
        }

        public double getValue() {
            try {
                Object value = NativeSandbox.value(getName());
                return value instanceof Number number ? number.doubleValue() : initialValue;
            } catch (UnsatisfiedLinkError e) {
                return initialValue;
            }
        }

        @Override public ConfigOption asConfigOption() { return this; }
        @Override public String getType() { return "double"; }
        @Override public Object getValueAsObject() { return getValue(); }
    }

    public static class IntegerSandboxOption extends ConfigOption implements SandboxOption {
        private final int initialValue;

        private IntegerSandboxOption(String name, int initialValue) {
            super(name);
            this.initialValue = initialValue;
        }

        public int getValue() {
            try {
                Object value = NativeSandbox.value(getName());
                return value instanceof Integer current ? current : initialValue;
            } catch (UnsatisfiedLinkError e) {
                return initialValue;
            }
        }

        @Override public ConfigOption asConfigOption() { return this; }
        @Override public String getType() { return "integer"; }
        @Override public Object getValueAsObject() { return getValue(); }
    }

    public static final class EnumSandboxOption extends IntegerSandboxOption {
        private EnumSandboxOption(String name, int initialValue) { super(name, initialValue); }

        @Override public String getType() { return "enum"; }
    }

    public interface SandboxOption {
        ConfigOption asConfigOption();

        default String getShortName() {
            String name = asConfigOption().getName();
            String[] parts = name.split("\\.");
            return parts.length == 2 ? parts[1] : name;
        }

        default String getTableName() {
            String[] parts = asConfigOption().getName().split("\\.");
            return parts.length == 2 ? parts[0] : null;
        }
    }

    public static SandboxOptions getInstance() { return instance; }
    public int getDayLengthMinutes() { return NativeSandbox.dayLengthMinutes(); }
    public boolean isUnstableScriptNameSpam() { return false; }

    public void toLua() {
        NativeSandbox.refreshLuaValues();
    }

    public SandboxOption getOptionByName(String name) {
        if (name == null) return null;
        return switch (name) {
            case "Zombies" -> zombies;
            case "Distribution" -> distribution;
            case "ZombieConfig.PopulationStartMultiplier" -> zombieConfig.populationStartMultiplier;
            case "ZombieConfig.PopulationMultiplier" -> zombieConfig.populationMultiplier;
            case "ZombieConfig.PopulationPeakMultiplier" -> zombieConfig.populationPeakMultiplier;
            case "ZombieConfig.PopulationPeakDay" -> zombieConfig.populationPeakDay;
            case "ZombieConfig.RespawnHours" -> zombieConfig.respawnHours;
            case "ZombieConfig.RespawnUnseenHours" -> zombieConfig.respawnUnseenHours;
            case "ZombieConfig.RespawnMultiplier" -> zombieConfig.respawnMultiplier;
            case "ZombieConfig.RedistributeHours" -> zombieConfig.redistributeHours;
            default -> options.computeIfAbsent(name, SandboxOptions::readOption);
        };
    }

    private static SandboxOption readOption(String name) {
        Object initial = NativeSandbox.value(name);
        if (initial == null) return null;
        if (initial instanceof Integer value) return new IntegerSandboxOption(name, value);
        if (initial instanceof Double value) return new DoubleSandboxOption(name, value);

        ConfigOption option;
        if (initial instanceof Boolean flag) {
            option = new BooleanConfigOption(name, flag) {
                @Override public boolean getValue() {
                    Object value = NativeSandbox.value(name);
                    return value instanceof Boolean current ? current : super.getValue();
                }
            };
        } else {
            option = new ConfigOption(name) {
                @Override public String getType() { return "string"; }
                @Override public Object getValueAsObject() { return NativeSandbox.value(name); }
            };
        }
        return () -> option;
    }

    public zombie.SandboxOptions.EnumSandboxOption nightDarkness = new EnumSandboxOption("NightDarkness", 3);
    public boolean doesPowerGridExist() { return true; }
}
