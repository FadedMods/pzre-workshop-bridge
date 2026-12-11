package zombie.ui;

import java.util.ArrayList;
import java.util.concurrent.atomic.AtomicLong;
import pzre.bridge.NativeSurvivorEquipment;
import se.krka.kahlua.vm.KahluaTable;
import zombie.characters.IsoGameCharacter;
import zombie.characters.SurvivorDesc;
import zombie.core.skinnedmodel.advancedanimation.AnimatedModel;
import zombie.core.skinnedmodel.advancedanimation.IAnimationVariableSlot;
import zombie.iso.IsoDirections;

public final class UI3DModel {
    private static final AtomicLong NEXT_ID = new AtomicLong();
    private final AnimatedModel animatedModel = new AnimatedModel();
    private final long id = NEXT_ID.incrementAndGet();
    private double x, y, width, height;
    private boolean visible = true;
    private IsoDirections direction = IsoDirections.S;

    public UI3DModel() {}
    public UI3DModel(KahluaTable table) {
        if (table == null) return;
        x = number(table.rawget("x"));
        y = number(table.rawget("y"));
        width = number(table.rawget("width"));
        height = number(table.rawget("height"));
    }

    private static double number(Object value) {
        return value instanceof Number n ? n.doubleValue() : 0.0;
    }

    public void setX(double value) { x = value; }
    public void setY(double value) { y = value; }
    public void setWidth(double value) { width = value; }
    public void setHeight(double value) { height = value; }
    public void setVisible(boolean value) { visible = value; }
    public Boolean isVisible() { return visible; }
    public void setCharacter(IsoGameCharacter character) { animatedModel.setCharacter(character); }
    public IsoGameCharacter getCharacter() { return animatedModel.getCharacter(); }
    public void setSurvivorDesc(SurvivorDesc desc) { animatedModel.setSurvivorDesc(desc); }
    public void setAnimate(boolean value) { animatedModel.setAnimate(value); }
    public void setAnimSetName(String name) { animatedModel.setAnimSetName(name); }
    public void setState(String state) { animatedModel.setState(state); }
    public String getState() { return animatedModel.getState(); }
    public void setVariable(String key, String value) { animatedModel.setVariable(key, value); }
    public void setVariable(String key, float value) { animatedModel.setVariable(key, value); }
    public void setVariable(String key, boolean value) { animatedModel.setVariable(key, value); }
    public Object getVariable(String key) { return animatedModel.getVariable(key); }
    public void clearVariable(String key) { animatedModel.clearVariable(key); }
    public void clearVariables() { animatedModel.clearVariables(); }

    public void setDirection(IsoDirections value) {
        direction = value;
        if (value != null) animatedModel.setAngle(value.ToVector());
    }

    public IsoDirections getDirection() { return direction; }

    public double previewYaw() {
        return animatedModel.previewYaw();
    }

    public void render() {
        if (!visible || width <= 0 || height <= 0 || !"player".equalsIgnoreCase(animatedModel.GetAnimSetName())) return;
        var owner = NativeSurvivorEquipment.owner(animatedModel.getCharacter());
        if (owner == null) return;
        double drawWidth = Math.min(width, height * 0.5);
        double drawHeight = drawWidth * 2;
        var variables = new ArrayList<IAnimationVariableSlot>();
        animatedModel.getGameVariables().forEach(variables::add);
        var keys = new String[variables.size()];
        var types = new byte[keys.length];
        var numbers = new float[keys.length];
        var strings = new String[keys.length];
        for (int i = 0; i < keys.length; ++i) {
            var variable = variables.get(i);
            keys[i] = variable.getKey();
            switch (variable.getType()) {
                case Boolean -> { types[i] = 1; numbers[i] = variable.getValueBool() ? 1 : 0; }
                case Float, Int -> { types[i] = 2; numbers[i] = variable.getValueFloat(); }
                case String -> { types[i] = 3; strings[i] = variable.getValueString(); }
                case Void -> { }
            }
        }
        submitPreview(id, owner.world(), owner.id(), (float)(x + (width - drawWidth) * 0.5),
                (float)(y + (height - drawHeight) * 0.5), (float)drawWidth, (float)drawHeight, (float)-previewYaw(),
                animatedModel.isAnimate(), animatedModel.getState(), keys, types, numbers, strings);
    }

    private static native void submitPreview(long widget, long world, long actor, float x, float y, float width,
            float height, float yaw, boolean animate, String state, String[] keys, byte[] types, float[] numbers,
            String[] strings);
}
