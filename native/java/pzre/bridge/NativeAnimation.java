package pzre.bridge;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import zombie.characters.IsoGameCharacter;
import zombie.core.skinnedmodel.advancedanimation.AnimationVariableHandle;
import zombie.core.skinnedmodel.advancedanimation.AnimationVariableSlotCallbackBool.CallbackGetStrongTyped;
import zombie.core.skinnedmodel.advancedanimation.AnimationVariableSlotCallbackBool.CallbackSetStrongTyped;
import zombie.core.skinnedmodel.advancedanimation.AnimationVariableType;
import zombie.core.skinnedmodel.advancedanimation.IAnimationVariableSlot;
import zombie.core.skinnedmodel.advancedanimation.IAnimationVariableSlotDescriptor;
import zombie.core.skinnedmodel.advancedanimation.IAnimationVariableSource;

/** Animation variables attached to a fork actor or a bridge-owned preview. */
public final class NativeAnimation {
    private NativeAnimation() {}

    public static final class Variables implements IAnimationVariableSource {
        private final IsoGameCharacter actor;
        private final LinkedHashMap<AnimationVariableHandle, Slot> slots = new LinkedHashMap<>();

        public Variables(IsoGameCharacter actor) { this.actor = actor; }

        private NativeSurvivorEquipment.Owner owner() {
            if (actor == null) return null;
            var owner = NativeSurvivorEquipment.owner(actor);
            return owner != null && supported() ? owner : null;
        }

        private Object value(AnimationVariableHandle handle) {
            if (handle == null) return null;
            var slot = slots.get(handle);
            return slot == null ? readValue(owner(), handle) : slot.value();
        }

        @Override public IAnimationVariableSlot getVariable(AnimationVariableHandle handle) {
            return value(handle) == null ? null : slots.computeIfAbsent(handle, Slot::new);
        }

        @Override public Iterable<IAnimationVariableSlot> getGameVariables() {
            var active = new ArrayList<IAnimationVariableSlot>();
            for (var slot : slots.values()) {
                if (slot.value() != null) active.add(slot);
            }
            return active;
        }

        @Override public String getVariableString(String name) { return asString(value(AnimationVariableHandle.alloc(name))); }
        @Override public float getVariableFloat(String name, float fallback) {
            Object value = value(AnimationVariableHandle.alloc(name));
            return value == null ? fallback : asFloat(value);
        }
        @Override public boolean getVariableBoolean(String name, boolean fallback) {
            Object value = value(AnimationVariableHandle.alloc(name));
            return value == null ? fallback : asBoolean(value);
        }

        public IAnimationVariableSlot set(String name, Object value) {
            var handle = AnimationVariableHandle.alloc(name);
            if (handle == null) return null;
            var slot = slots.computeIfAbsent(handle, Slot::new);
            return slot.update(value) ? slot : null;
        }

        public void clear(String name) {
            var handle = AnimationVariableHandle.alloc(name);
            if (handle == null) return;
            var slot = slots.get(handle);
            if (slot != null) slot.clear();
            else store(owner(), handle, null);
        }

        public void clear() {
            for (var slot : slots.values()) slot.clear();
        }

        public void reportEvent(String event) {
            var owner = owner();
            if (owner != null && event != null) report(owner.world(), owner.id(), event);
        }

        public void bindBoolean(String name, CallbackGetStrongTyped getter, CallbackSetStrongTyped setter,
                                IAnimationVariableSlotDescriptor descriptor) {
            var handle = AnimationVariableHandle.alloc(name);
            if (handle == null || getter == null) return;
            var slot = slots.computeIfAbsent(handle, Slot::new);
            slot.getter = getter;
            slot.setter = setter;
            slot.descriptor = descriptor;
            slot.local = null;
            var owner = owner();
            if (owner != null) store(owner, handle, Boolean.TRUE.equals(getter.get()));
        }

        public void publish() {
            var owner = owner();
            if (owner == null) return;
            for (var slot : slots.values()) {
                if (slot.local != null && store(owner, slot.handle, slot.local))
                    slot.local = null;
            }
        }

        private final class Slot implements IAnimationVariableSlot {
            private final AnimationVariableHandle handle;
            private Object local;
            private CallbackGetStrongTyped getter;
            private CallbackSetStrongTyped setter;
            private IAnimationVariableSlotDescriptor descriptor;
            private boolean readOnly;

            Slot(AnimationVariableHandle handle) { this.handle = handle; }

            Object value() {
                if (getter != null) return Boolean.TRUE.equals(getter.get());
                var owner = owner();
                if (owner == null) return local;
                return readValue(owner, handle);
            }

            boolean update(Object value) {
                if (isReadOnly()) return false;
                var owner = owner();
                if (getter != null) {
                    setter.accept(asBoolean(value));
                    if (owner != null) store(owner, handle, Boolean.TRUE.equals(getter.get()));
                    return true;
                }
                if (owner == null) {
                    local = value;
                    return true;
                }
                if (!store(owner, handle, value)) return false;
                local = null;
                return true;
            }

            @Override public AnimationVariableHandle getHandle() { return handle; }
            @Override public String getKey() { return handle.getVariableName(); }
            @Override public String getValueString() { return asString(value()); }
            @Override public float getValueFloat() { return asFloat(value()); }
            @Override public int getValueInt() { return (int) getValueFloat(); }
            @Override public boolean getValueBool() { return asBoolean(value()); }
            @Override public void setValue(String value) { update(value); }
            @Override public void setValue(float value) { update(value); }
            @Override public void setValue(int value) { update(value); }
            @Override public void setValue(boolean value) { update(value); }
            @Override public void clear() { update(null); }
            @Override public boolean isReadOnly() { return readOnly || (getter != null && setter == null); }
            @Override public boolean setReadOnly(boolean value) {
                boolean previous = readOnly;
                readOnly = value;
                return previous;
            }
            @Override public String getDescription(IAnimationVariableSource source) {
                return descriptor == null ? "" : descriptor.getDescription(source);
            }
            @Override public AnimationVariableType getType() {
                Object value = value();
                if (value instanceof Boolean) return AnimationVariableType.Boolean;
                if (value instanceof Integer) return AnimationVariableType.Int;
                if (value instanceof Number) return AnimationVariableType.Float;
                if (value instanceof String) return AnimationVariableType.String;
                return AnimationVariableType.Void;
            }
            @Override public boolean canConvertFrom(String value) {
                if (value == null) return false;
                return switch (getType()) {
                    case Boolean -> value.equalsIgnoreCase("true") || value.equalsIgnoreCase("false");
                    case Int, Float -> Float.isFinite(parse(value));
                    default -> true;
                };
            }
        }
    }

    private static Object readValue(NativeSurvivorEquipment.Owner owner, AnimationVariableHandle handle) {
        return owner == null ? null : read(owner.world(), owner.id(), handle.getVariableName());
    }

    private static boolean store(NativeSurvivorEquipment.Owner owner, AnimationVariableHandle handle, Object value) {
        if (owner == null) return false;
        String key = handle.getVariableName();
        if (value instanceof Boolean flag)
            return write(owner.world(), owner.id(), key, 1, flag ? 1.f : 0.f, null);
        if (value instanceof Number number)
            return write(owner.world(), owner.id(), key, 2, number.floatValue(), null);
        if (value instanceof String text)
            return write(owner.world(), owner.id(), key, 3, 0.f, text);
        return write(owner.world(), owner.id(), key, 0, 0.f, null);
    }

    private static String asString(Object value) { return value == null ? "" : value.toString(); }
    private static boolean asBoolean(Object value) {
        if (value instanceof Boolean flag) return flag;
        if (value instanceof Number number) return number.floatValue() != 0.f;
        return value instanceof String text && text.equalsIgnoreCase("true");
    }
    private static float asFloat(Object value) {
        if (value instanceof Number number) return number.floatValue();
        if (value instanceof Boolean flag) return flag ? 1.f : 0.f;
        if (value instanceof String text) {
            float parsed = parse(text);
            if (Float.isFinite(parsed)) return parsed;
        }
        return 0.f;
    }
    private static float parse(String text) {
        try { return Float.parseFloat(text); }
        catch (NumberFormatException invalid) { return Float.NaN; }
    }

    private static native boolean supported();
    private static native Object read(long world, long actor, String key);
    private static native boolean write(long world, long actor, String key, int kind, float number, String text);
    private static native boolean report(long world, long actor, String event);
}
