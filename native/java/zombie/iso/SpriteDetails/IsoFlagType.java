package zombie.iso.SpriteDetails;

import java.util.HashMap;
import java.util.Map;

public enum IsoFlagType {
    collideW, collideN, solidfloor, noStart, windowW, windowN, hidewalls, exterior,
    NoWallLighting, doorW, doorN, transparentW, transparentN, WallOverlay, FloorOverlay, vegitation,
    burning, burntOut, unflamable, cutW, cutN, tableN, tableNW, tableW,
    tableSW, tableS, tableSE, tableE, tableNE, halfheight, HasRainSplashes, HasRaindrop,
    solid, trans, pushable, solidtrans, invisible, floorS, floorE, shelfS,
    shelfE, alwaysDraw, ontable, transparentFloor, climbSheetW, climbSheetN, climbSheetTopN, climbSheetTopW,
    attachtostairs, sheetCurtains, waterPiped, HoppableN, HoppableW, bed, blueprint, canPathW,
    canPathN, blocksight, climbSheetE, climbSheetS, climbSheetTopE, climbSheetTopS, makeWindowInvincible, water,
    canBeCut, canBeRemoved, taintedWater, smoke, attachedN, attachedS, attachedE, attachedW,
    attachedFloor, attachedSurface, attachedCeiling, attachedNW, ForceAmbient, WallSE, WindowN, WindowW,
    FloorHeightOneThird, FloorHeightTwoThirds, CantClimb, diamondFloor, attachedSE, TallHoppableW, WallWTrans, TallHoppableN,
    WallNTrans, container, DoorWallW, DoorWallN, WallW, WallN, WallNW, SpearOnlyAttackThrough,
    forceRender, open, SpriteConfig, BlockRain, EntityScript, isEave, openAir, HasLightOnSprite,
    unlit, NeverCutaway, DoubleDoor1, DoubleDoor2, IsFloorAttached, FloorAttachmentN, FloorAttachmentS, FloorAttachmentE,
    FloorAttachmentW, MAX;

    private static final IsoFlagType[] indexed = values();
    private static final Map<String, IsoFlagType> named = new HashMap<>();

    static {
        for (IsoFlagType flag : indexed)
            named.put(flag.name(), flag);
    }

    public int index() { return ordinal(); }
    public static IsoFlagType fromIndex(int index) { return indexed[index]; }
    public static IsoFlagType FromString(String name) { return named.getOrDefault(name, MAX); }
}
