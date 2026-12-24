package zombie.characters.component;

/** One gameplay sample from the same bindings as the stock Lua keyboard. */
public final class CharacterInputComponent {
    private int buttons, previous;
    private boolean forceAim, forceRun, forceSprint, toggleAim;
    public void sample(int mask) {
        previous = buttons;
        buttons = mask;
        frameStep();
    }
    public void frameStep() { updateToggleToAim(); }
    public void setToggleAim(boolean enabled) { toggleAim = enabled; }
    public void updateToggleToAim() {
        if (toggleAim && (buttons & ~previous & 1) != 0) toggleForceAim();
    }
    public boolean isForceAim() { return forceAim; }
    public void setForceAim(boolean value) { forceAim = value; }
    public boolean toggleForceAim() { return forceAim = !forceAim; }
    public boolean isForceSprint() { return forceSprint; }
    public void setForceSprint(boolean value) { forceSprint = value; }
    public boolean isForceRun() { return forceRun; }
    public void setForceRun(boolean value) { forceRun = value; }
    public boolean isAimKeyDownInternal() { return (buttons & 1) != 0; }
    public boolean isAimKeyDown() { return forceAim || (!toggleAim && isAimKeyDownInternal()); }
    public boolean isPrecisionAimKeyDownInternal() { return isAimKeyDownInternal(); }
    public boolean isPrecisionAimKeyDown() { return isPrecisionAimKeyDownInternal(); }
    public boolean isAttackButtonDown() { return (buttons & 2) != 0; }
    public boolean isRunButtonDown() { return forceRun || (buttons & 4) != 0; }
    public boolean isSprintButtonDown() { return forceSprint || (buttons & 8) != 0; }
    private boolean isReloadWeaponButtonDownInternal() { return (buttons & 16) != 0; }
    private boolean isRackFirearmButtonDownInternal() { return (buttons & 32) != 0; }
    public boolean isReloadWeaponButtonPressed() { return isReloadWeaponButtonDownInternal() && (previous & 16) == 0; }
    public boolean isRackFirearmButtonPressed() { return isRackFirearmButtonDownInternal() && (previous & 32) == 0; }

    public boolean isJoypadAimingAxisApplied() { return false; }

    public zombie.characters.CharacterInputMode getInputMode() { return null; }
    public boolean isJoypadIgnoreAim() { return false; }
    public boolean isJoypadIgnoreAimUntilCentered() { return false; }
}
