import pz.escapefromzomboidfirearms.zb.DeviceGate;
import zombie.characters.CharacterTimedActions.BaseAction;
import zombie.characters.IsoGameCharacter;
import zombie.inventory.InventoryItem;
import zombie.inventory.types.HandWeapon;

/** Runs the original EFZ hand visibility predicates against detached bridge objects. */
public final class EFZHandStateCheck {
    private static final class Actor extends IsoGameCharacter {
        final HandWeapon rifle = new HandWeapon("EscapeFromZomboidFirearms.M4A1");
        final InventoryItem secondary = new HandWeapon("Base.Pistol");
        @Override public InventoryItem getPrimaryHandItem() { return rifle; }
        @Override public InventoryItem getSecondaryHandItem() { return secondary; }
    }
    private static void expect(Actor actor, boolean primary, boolean secondary) {
        if (DeviceGate.weaponDrawn(actor) != primary || DeviceGate.secondaryDrawn(actor) != secondary)
            throw new AssertionError("Expected drawn hands " + primary + "/" + secondary);
    }
    public static void main(String[] args) {
        var actor = new Actor();
        expect(actor, true, true);
        var action = new BaseAction(actor);
        actor.getCharacterActions().push(action);
        expect(actor, true, true);
        action.setOverrideHandModelsObject(actor.rifle, "GunMagazine", true);
        expect(actor, true, false);
        action.setOverrideHandModelsString(null, "GunMagazine");
        expect(actor, false, false);
        action.setOverrideHandModels(null, actor.secondary);
        expect(actor, false, true);
        actor.getCharacterActions().pop();
        expect(actor, true, true);
        actor.overrideSecondaryHandModel = "GunMagazine";
        expect(actor, true, false);
        System.out.println("DeviceGate passed seven detached primary/secondary hand checks");
    }
}
