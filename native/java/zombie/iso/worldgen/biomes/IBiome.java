package zombie.iso.worldgen.biomes;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public interface IBiome {
    java.lang.String name();
    java.util.Map<zombie.iso.worldgen.biomes.FeatureType, java.util.List<zombie.iso.worldgen.biomes.Feature>> getFeatures();
    java.util.Map<java.lang.String, java.util.List<zombie.iso.worldgen.biomes.Feature>> getReplacements();
    java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Landscape> landscape();
    zombie.iso.worldgen.biomes.IBiome landscape(zombie.iso.worldgen.biomes.BiomeType.Landscape p0);
    zombie.iso.worldgen.biomes.IBiome landscape(java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Landscape> p0);
    java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Plant> plant();
    zombie.iso.worldgen.biomes.IBiome plant(zombie.iso.worldgen.biomes.BiomeType.Plant p0);
    zombie.iso.worldgen.biomes.IBiome plant(java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Plant> p0);
    java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Bush> bush();
    zombie.iso.worldgen.biomes.IBiome bush(zombie.iso.worldgen.biomes.BiomeType.Bush p0);
    zombie.iso.worldgen.biomes.IBiome bush(java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Bush> p0);
    java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Temperature> temperature();
    zombie.iso.worldgen.biomes.IBiome temperature(zombie.iso.worldgen.biomes.BiomeType.Temperature p0);
    zombie.iso.worldgen.biomes.IBiome temperature(java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Temperature> p0);
    java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Hygrometry> hygrometry();
    zombie.iso.worldgen.biomes.IBiome hygrometry(zombie.iso.worldgen.biomes.BiomeType.Hygrometry p0);
    zombie.iso.worldgen.biomes.IBiome hygrometry(java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.Hygrometry> p0);
    java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.OreLevel> oreLevel();
    zombie.iso.worldgen.biomes.IBiome oreLevel(zombie.iso.worldgen.biomes.BiomeType.OreLevel p0);
    zombie.iso.worldgen.biomes.IBiome oreLevel(java.util.EnumSet<zombie.iso.worldgen.biomes.BiomeType.OreLevel> p0);
    java.util.Map<zombie.iso.worldgen.biomes.FeatureType, java.util.List<java.lang.String>> placements();
    zombie.iso.worldgen.biomes.IBiome placements(java.util.Map<zombie.iso.worldgen.biomes.FeatureType, java.util.List<java.lang.String>> p0);
    java.util.Map<zombie.iso.worldgen.biomes.FeatureType, java.util.Map<zombie.iso.worldgen.biomes.FeatureType, java.util.List<zombie.iso.worldgen.biomes.IBiome>>> subBiomes();
    zombie.iso.worldgen.biomes.IBiome subBiomes(java.util.Map<zombie.iso.worldgen.biomes.FeatureType, java.util.Map<zombie.iso.worldgen.biomes.FeatureType, java.util.List<zombie.iso.worldgen.biomes.IBiome>>> p0);
    java.util.List<java.lang.String> protectedList();
    zombie.iso.worldgen.biomes.IBiome protectedList(java.util.List<java.lang.String> p0);
    java.lang.String parent();
    boolean generate();
    float zombies();
    zombie.iso.worldgen.biomes.IBiome zombies(float p0);
    zombie.iso.worldgen.biomes.Grass grass();
    zombie.iso.worldgen.biomes.IBiome grass(zombie.iso.worldgen.biomes.Grass p0);
}
