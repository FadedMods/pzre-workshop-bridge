package zombie.entity.components.fluids;

import java.util.concurrent.ConcurrentHashMap;

/** A liquid type identified by its name in the native fluid registry. */
public final class Fluid {
    private static final ConcurrentHashMap<String, Fluid> types = new ConcurrentHashMap<>();

    public static final Fluid Water = named("Water");
    public static final Fluid TaintedWater = named("TaintedWater");
    public static final Fluid Bleach = named("Bleach");
    public static final Fluid Alcohol = named("Alcohol");
    public static final Fluid Petrol = named("Petrol");
    public static final Fluid HairDye = named("HairDye");
    public static final Fluid CowMilk = named("CowMilk");
    public static final Fluid SheepMilk = named("SheepMilk");

    private final String name;

    private Fluid(String name) { this.name = name; }

    static Fluid named(String name) { return name == null ? null : types.computeIfAbsent(name, Fluid::new); }

    public String getFluidTypeString() { return name; }

    public boolean isCategory(zombie.entity.components.fluids.FluidCategory p0) { return false; }
}
