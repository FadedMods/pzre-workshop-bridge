package zombie.characters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public enum CharacterJoypadButtonBinding {
    Aim, PrecisionAim, Melee, Attack, Run, Interact, WalkTo, Crouch, ReloadWeapon, RackFirearm, Sprint, CancelAction, ManualFloorAtk, Inventory, Loot, ClosePanel, CycleLoot, CycleInventory, CycleTabsLeft, CycleTabsRight, TransferItem, InteractOptions, ClimbThrough, SmashWindow, Brakes, CruiseControl, ZoomIn, ZoomOut;
    public static zombie.characters.CharacterJoypadButtonBinding[] allBindings() { return values(); }
    public zombie.input.JoypadAxis1d getJoypadAxis1d() { return null; }
    public zombie.input.JoypadAxis2d getJoypadAxis2d() { return null; }
    public zombie.input.JoypadButton getJoypadButton() { return null; }
    public java.lang.String getNameTranslationKey() { return null; }

    public boolean isDown(int p0) { return false; }
}
