package zombie.characters;

import pzre.bridge.NativeLua;
import pzre.bridge.NativeSurvivors.Actor;
import se.krka.kahlua.vm.KahluaTable;
import zombie.core.ImmutableColor;
import zombie.core.skinnedmodel.visual.HumanVisual;

/** Authored appearance carried between the native survivor and its mod data. */
record SurvivorAppearance(boolean female, String hairModel, String beardModel,
                          String skinTextureName, int skinTextureIndex, ImmutableColor hairColor,
                          ImmutableColor beardColor, ImmutableColor naturalHairColor,
                          ImmutableColor naturalBeardColor, ImmutableColor skinColor) {
    private static final String KEY = "PZREBridge.SurvivorAppearance";

    static SurvivorAppearance from(HumanVisual visual) {
        return new SurvivorAppearance(visual.isFemale(), visual.getHairModel(), visual.getBeardModel(),
                visual.getAssignedSkinTexture(), visual.getSkinTextureIndex(), visual.getHairColor(),
                visual.getBeardColor(), visual.getNaturalHairColor(), visual.getNaturalBeardColor(),
                visual.getSkinColor());
    }

    void save(KahluaTable owner) {
        KahluaTable appearance = NativeLua.newTable();
        appearance.rawset("female", female);
        appearance.rawset("hairModel", hairModel);
        appearance.rawset("beardModel", beardModel);
        appearance.rawset("skinTextureName", skinTextureName);
        appearance.rawset("skinTextureIndex", skinTextureIndex);
        appearance.rawset("hairColor", colorTable(hairColor));
        appearance.rawset("beardColor", colorTable(beardColor));
        appearance.rawset("naturalHairColor", colorTable(naturalHairColor));
        appearance.rawset("naturalBeardColor", colorTable(naturalBeardColor));
        appearance.rawset("skinColor", colorTable(skinColor));
        owner.rawset(KEY, appearance);
    }

    static SurvivorAppearance load(KahluaTable owner) {
        if (!(owner.rawget(KEY) instanceof KahluaTable appearance) ||
                !(appearance.rawget("female") instanceof Boolean female))
            return null;
        int index = appearance.rawget("skinTextureIndex") instanceof Number number ? number.intValue() : -1;
        return new SurvivorAppearance(female, string(appearance, "hairModel"), string(appearance, "beardModel"),
                string(appearance, "skinTextureName"), index, color(appearance, "hairColor"),
                color(appearance, "beardColor"), color(appearance, "naturalHairColor"),
                color(appearance, "naturalBeardColor"), color(appearance, "skinColor"));
    }

    void restore(SurvivorDesc descriptor, HumanVisual visual) {
        descriptor.setFemale(female);
        visual.setHairModel(hairModel);
        visual.setBeardModel(beardModel);
        visual.setSkinTextureName(skinTextureName);
        visual.setSkinTextureIndex(skinTextureIndex);
        visual.setHairColor(hairColor);
        visual.setBeardColor(beardColor);
        visual.setNaturalHairColor(naturalHairColor);
        visual.setNaturalBeardColor(naturalBeardColor);
        visual.setSkinColor(skinColor);
    }

    void apply(Actor body) {
        if (!body.applyAppearance(female, hairModel, beardModel, skinTextureIndex, skinTextureName,
                tint(hairColor), tint(beardColor)))
            throw new IllegalStateException("Native survivor appearance change was rejected");
    }

    void refresh(Actor body, KahluaTable owner) {
        Object previous = owner.rawget(KEY);
        save(owner);
        try {
            apply(body);
        } catch (RuntimeException | Error failure) {
            try {
                owner.rawset(KEY, previous);
            } catch (RuntimeException | Error cleanup) {
                failure.addSuppressed(cleanup);
            }
            throw failure;
        }
    }

    private static float[] tint(ImmutableColor color) {
        return color == null ? null : new float[] {color.r, color.g, color.b};
    }

    private static String string(KahluaTable appearance, String key) {
        return appearance.rawget(key) instanceof String value ? value : null;
    }

    private static KahluaTable colorTable(ImmutableColor color) {
        if (color == null)
            return null;
        KahluaTable table = NativeLua.newTable();
        table.rawset(1, Double.valueOf(color.r));
        table.rawset(2, Double.valueOf(color.g));
        table.rawset(3, Double.valueOf(color.b));
        table.rawset(4, Double.valueOf(color.a));
        return table;
    }

    private static ImmutableColor color(KahluaTable appearance, String key) {
        if (appearance.rawget(key) instanceof KahluaTable table &&
                table.rawget(1) instanceof Number r && table.rawget(2) instanceof Number g &&
                table.rawget(3) instanceof Number b && table.rawget(4) instanceof Number a)
            return new ImmutableColor(r.floatValue(), g.floatValue(), b.floatValue(), a.floatValue());
        return null;
    }
}
