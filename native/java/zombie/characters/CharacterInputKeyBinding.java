package zombie.characters;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public enum CharacterInputKeyBinding {
    Forward, Backward, Left, Right, Aim, Melee, Attack, Run, Interact, WalkTo, Crouch, ReloadWeapon, RackFirearm, Sprint, CancelAction, ManualFloorAtk, ZoomIn, ZoomOut;
    public boolean isCtrlKey() { return false; }
    public boolean isKeyDown() { return false; }
    public boolean isMouseKey() { return false; }

    public boolean isMouseOrControlKeyOverInventory() { return false; }
}
