package zombie.entity.components.crafting;

import java.util.ArrayList;
import zombie.scripting.entity.components.crafting.CraftRecipe;

public class CraftRecipeMonitor {
    public static CraftRecipeMonitor Create() { return new CraftRecipeMonitor(); }
    public void setPrintToConsole(boolean print) {}
    public void reset() {}
    public void setRecipe(CraftRecipe recipe) {}
    public CraftRecipe getRecipe() { return null; }
    public ArrayList<String> GetLines() { return new ArrayList<>(); }
    public CraftRecipeMonitor seal() { return this; }
    public void open() {}
    public void close() {}
    public boolean canLog() { return false; }
    public void warn(String s) {}
    public void success(String s) {}
    public void log(String s) {}
}
