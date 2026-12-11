package zombie.entity.components.crafting;

import java.util.Objects;
import zombie.iso.IsoObject;

/** The world object and recipe-tag query of a registered crafting station. */
public final class CraftBench {
    private final IsoObject station;
    private String recipeTagQuery;

    public CraftBench(IsoObject station, String recipeTagQuery) {
        this.station = Objects.requireNonNull(station);
        this.recipeTagQuery = recipeTagQuery;
    }

    public IsoObject station() { return station; }
    public String getRecipeTagQuery() { return recipeTagQuery; }
    public void setRecipeTagQuery(String query) { recipeTagQuery = query; }
}
