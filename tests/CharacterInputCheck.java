import zombie.characters.component.CharacterInputComponent;

public class CharacterInputCheck {
    public static void main(String[] args) {
        var input = new CharacterInputComponent();
        input.sample(63);
        if (!input.isAimKeyDown() || !input.isAttackButtonDown() || !input.isRunButtonDown()
                || !input.isSprintButtonDown() || !input.isReloadWeaponButtonPressed()
                || !input.isRackFirearmButtonPressed()) throw new AssertionError("down");
        input.sample(63);
        if (input.isReloadWeaponButtonPressed() || input.isRackFirearmButtonPressed())
            throw new AssertionError("held repeated");
        input.sample(0);
        if (input.isAimKeyDown() || input.isAttackButtonDown()) throw new AssertionError("release");
        input.setToggleAim(true);
        input.sample(1);
        input.sample(0);
        if (!input.isForceAim()) throw new AssertionError("toggle");
        input.sample(1);
        if (input.isForceAim()) throw new AssertionError("toggle release");
        System.out.println("Action mask, edge, release and toggle checks passed");
    }
}
