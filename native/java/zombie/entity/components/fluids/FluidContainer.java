package zombie.entity.components.fluids;

import pzre.bridge.NativeTransactions;
import zombie.core.Color;
import zombie.entity.Component;
import zombie.inventory.InventoryItem;

/** An inventory fluid component backed by the native item and its saved liquid mixture. */
public class FluidContainer extends Component {
    private enum Change { ADJUST, ADJUST_SPECIFIC, ADD, REMOVE }

    private final long world;
    private final int item;

    public FluidContainer(InventoryItem owner, long world, int item) {
        super(owner);
        this.world = world;
        this.item = item;
    }

    public float getAmount() { return data().amount(); }
    public float getCapacity() { return data().capacity(); }
    public boolean isEmpty() { return getAmount() == 0f; }
    public boolean isTainted() { return data().tainted(); }
    public boolean isPoisonous() { return data().poisonous(); }
    public Color getColor() { return data().color(); }

    public Fluid getPrimaryFluid() {
        var data = data();
        int primary = 0;
        float most = 0f;
        for (int i = 0; i < data.types().length; i++) {
            if (data.volumes()[i] > most) {
                primary = data.types()[i];
                most = data.volumes()[i];
            }
        }
        return primary == 0 ? null : Fluid.named(NativeTransactions.fluidName(world, primary));
    }

    public boolean isPureFluid(Fluid fluid) {
        var data = data();
        int id = id(fluid);
        if (id == 0 || data.amount() <= 0f) return false;
        boolean present = false;
        for (int type : data.types()) {
            if (type == id) present = true;
            else if (type != 0) return false;
        }
        return present;
    }

    public float getSpecificFluidAmount(Fluid fluid) {
        int id = id(fluid);
        if (id == 0) return 0f;
        var data = data();
        for (int i = 0; i < data.types().length; i++)
            if (data.types()[i] == id) return data.volumes()[i];
        return 0f;
    }

    public void adjustAmount(float amount) { update(Change.ADJUST, 0, amount); }
    public void adjustSpecificFluidAmount(Fluid fluid, float amount) { update(Change.ADJUST_SPECIFIC, id(fluid), amount); }
    public void addFluid(Fluid fluid, float amount) { update(Change.ADD, id(fluid), amount); }
    public void removeFluid(float amount) { update(Change.REMOVE, 0, amount); }
    public void removeFluid() { update(Change.REMOVE, 0, getAmount()); }

    public static void Transfer(FluidContainer source, FluidContainer target, float amount, boolean copy) {
        if (source == null || target == null) return;
        if (source.world != target.world ||
                !NativeTransactions.transferItemFluid(source.world, source.item, target.item, amount, copy))
            throw new IllegalStateException("Could not transfer native inventory fluid");
    }

    private int id(Fluid fluid) {
        return fluid == null ? 0 : NativeTransactions.fluidId(world, fluid.getFluidTypeString());
    }

    private NativeTransactions.FluidData data() {
        var data = NativeTransactions.itemFluid(world, item);
        if (data == null) throw new IllegalStateException("Fluid container requires the current native inventory item");
        return data;
    }

    private void update(Change change, int id, float amount) {
        if (!NativeTransactions.updateItemFluid(world, item, change.ordinal(), id, amount))
            throw new IllegalStateException("Could not change the native inventory fluid");
    }

    public boolean isTaintedStatusKnown() { return false; }
}
