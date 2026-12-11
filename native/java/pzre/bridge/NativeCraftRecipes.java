package pzre.bridge;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import zombie.inventory.InventoryItem;

public final class NativeCraftRecipes {
    private NativeCraftRecipes() {}

    private record Row(byte[] name, byte[] category, int time, int inputCount, int outputCount) {}
    private record OutcomeRow(long sequence, byte[] recipe, int status) {}
    private record CraftItemsRow(int[][] matchedInputIds, int[] createdItemPairs) {}
    public record Entry(String name, String category, int time, int inputCount, int outputCount) {}
    public enum OutcomeStatus { COMPLETED, INPUTS_UNAVAILABLE, REFUSED, INTERRUPTED }
    public record Outcome(long sequence, String recipe, OutcomeStatus status) {}
    public record CreatedItem(int id, int container) {}
    public record CraftItems(List<List<Integer>> matchedInputIds, List<CreatedItem> createdItems) {}

    private static String text(byte[] bytes) { return new String(bytes, StandardCharsets.UTF_8); }

    public static Entry read(String name) {
        if (name == null) return null;
        Row row = readNative(name.getBytes(StandardCharsets.UTF_8));
        return row == null ? null : new Entry(text(row.name()), text(row.category()), row.time(), row.inputCount(), row.outputCount());
    }

    public static String[] names() {
        byte[][] values = namesNative();
        String[] result = new String[values.length];
        for (int index = 0; index < values.length; index++)
            result[index] = text(values[index]);
        return result;
    }

    public static String[] evolvedNames() {
        byte[][] values = evolvedNamesNative();
        String[] result = new String[values.length];
        for (int index = 0; index < values.length; index++)
            result[index] = text(values[index]);
        return result;
    }

    public static InventoryItem addEvolvedIngredient(long world, String recipe, int base, int ingredient) {
        if (recipe == null) return null;
        int result = addEvolvedIngredientNative(world, recipe.getBytes(StandardCharsets.UTF_8), base, ingredient);
        return NativeTransactions.item(world, result);
    }

    /** Checks the local player's native recipe requirements during the current world callback. */
    public static boolean canCraft(long world, String name) {
        return name != null && requestNative(world, name.getBytes(StandardCharsets.UTF_8), false);
    }

    /** Submits one timed native craft request for the local player in the current world callback. */
    public static boolean queueCraft(long world, String name) {
        return name != null && requestNative(world, name.getBytes(StandardCharsets.UTF_8), true);
    }

    public static native boolean canReach(long world, int fromX, int fromY, int toX, int toY, int z);

    /** The number of crafts the local player can perform in this frame, capped at 99. */
    public static int maxCrafts(long world, String name) {
        return name == null ? 0 : maxCraftsNative(world, name.getBytes(StandardCharsets.UTF_8));
    }

    /** Queues up to the requested number of crafts. The request must be between 1 and 99. */
    public static int queueCrafts(long world, String name, int count) {
        return name == null ? 0 : queueCraftsNative(world, name.getBytes(StandardCharsets.UTF_8), count);
    }

    /** Returns one ticket for each craft the native request queue accepted. */
    public static int[] queueTrackedCrafts(long world, String name, int count) {
        return name == null ? new int[0] : queueTrackedCraftsNative(world, name.getBytes(StandardCharsets.UTF_8), count);
    }

    /** During a world callback, returns the items selected for each input rule, or null if the craft is unavailable. */
    public static List<List<InventoryItem>> previewInputs(long world, String name) {
        if (name == null) return null;
        int[][] matches = previewInputsNative(world, name.getBytes(StandardCharsets.UTF_8));
        if (matches == null) return null;
        var result = new ArrayList<List<InventoryItem>>(matches.length);
        for (int[] input : matches) {
            var items = new ArrayList<InventoryItem>(input.length);
            for (int id : input) {
                InventoryItem item = NativeTransactions.item(world, id);
                if (item == null) return null;
                items.add(item);
            }
            result.add(List.copyOf(items));
        }
        return List.copyOf(result);
    }

    /** Reads local craft outcomes on the simulation thread. Start at zero and keep the latest sequence for this world. */
    public static List<Outcome> outcomesAfter(long world, long sequence) {
        if (sequence < 0) throw new IllegalArgumentException("Craft outcome sequence must be nonnegative");
        OutcomeRow[] rows = outcomesAfterNative(world, sequence);
        if (rows == null || rows.length == 0) return List.of();
        OutcomeStatus[] statuses = OutcomeStatus.values();
        var results = new ArrayList<Outcome>(rows.length);
        for (OutcomeRow row : rows)
            results.add(new Outcome(row.sequence(), text(row.recipe()), statuses[row.status()]));
        return List.copyOf(results);
    }

    /** Returns the terminal outcome for a tracked craft in this world while it is in the outcome history. */
    public static Outcome outcomeForTicket(long world, int ticket) {
        OutcomeRow row = outcomeForTicketNative(world, ticket);
        return row == null ? null : new Outcome(row.sequence(), text(row.recipe()), OutcomeStatus.values()[row.status()]);
    }

    /** Reads the item IDs and result containers recorded for one completed craft in this world. */
    public static CraftItems itemsForOutcome(long world, long sequence) {
        if (sequence < 0) throw new IllegalArgumentException("Craft outcome sequence must be nonnegative");
        CraftItemsRow row = itemsForOutcomeNative(world, sequence);
        if (row == null) return null;
        var inputs = new ArrayList<List<Integer>>(row.matchedInputIds().length);
        for (int[] input : row.matchedInputIds()) {
            var ids = new ArrayList<Integer>(input.length);
            for (int id : input) ids.add(id);
            inputs.add(List.copyOf(ids));
        }
        int[] pairs = row.createdItemPairs();
        var created = new ArrayList<CreatedItem>(pairs.length / 2);
        for (int index = 0; index < pairs.length; index += 2)
            created.add(new CreatedItem(pairs[index], pairs[index + 1]));
        return new CraftItems(List.copyOf(inputs), List.copyOf(created));
    }

    private static native Row readNative(byte[] name);
    private static native byte[][] namesNative();
    private static native byte[][] evolvedNamesNative();
    private static native int addEvolvedIngredientNative(long world, byte[] recipe, int base, int ingredient);
    private static native boolean requestNative(long world, byte[] name, boolean queue);
    private static native int maxCraftsNative(long world, byte[] name);
    private static native int queueCraftsNative(long world, byte[] name, int count);
    private static native int[] queueTrackedCraftsNative(long world, byte[] name, int count);
    private static native int[][] previewInputsNative(long world, byte[] name);
    private static native OutcomeRow[] outcomesAfterNative(long world, long sequence);
    private static native OutcomeRow outcomeForTicketNative(long world, int ticket);
    private static native CraftItemsRow itemsForOutcomeNative(long world, long sequence);
}
