package zombie.characters;

import java.util.Stack;
import zombie.characters.CharacterTimedActions.BaseAction;
import zombie.characters.component.CharacterInputComponent;

import pzre.bridge.NativeActors;
import pzre.bridge.NativeActors.PlayerState;
import pzre.bridge.NativeAnimation;
import pzre.bridge.NativeCharacterVitals;
import pzre.bridge.NativeHumanCombat;
import pzre.bridge.NativeLua;
import pzre.bridge.NativeSurvivorEquipment;
import pzre.bridge.NativeTransactions;
import pzre.bridge.NativeTraversal;
import pzre.bridge.NativeWeapons;
import zombie.WorldSoundManager;
import zombie.ai.State;
import zombie.Lua.LuaEventManager;
import zombie.ai.astar.AStarPathFinderResult;
import zombie.ai.astar.Mover;
import zombie.ai.states.OpenWindowState;
import se.krka.kahlua.vm.KahluaTable;
import zombie.characters.AttachedItems.AttachedItems;
import zombie.characters.AttachedItems.AttachedLocations;
import zombie.characters.BodyDamage.BodyDamage;
import zombie.characters.Moodles.Moodles;
import zombie.characters.WornItems.BodyLocations;
import zombie.characters.WornItems.WornItems;
import zombie.characters.action.ActionContext;
import zombie.characters.component.StateMachineComponent;
import zombie.characters.skills.PerkFactory.Perk;
import zombie.characters.skills.PerkFactory.Perks;
import zombie.core.Core;
import zombie.core.opengl.Shader;
import zombie.core.textures.ColorInfo;
import zombie.iso.IsoObject;
import zombie.core.physics.RagdollController;
import zombie.core.skinnedmodel.advancedanimation.AnimationVariableHandle;
import zombie.core.skinnedmodel.advancedanimation.AnimationVariableSlotCallbackBool.CallbackGetStrongTyped;
import zombie.core.skinnedmodel.advancedanimation.AnimationVariableSlotCallbackBool.CallbackSetStrongTyped;
import zombie.core.skinnedmodel.advancedanimation.IAnimationVariableSlot;
import zombie.core.skinnedmodel.advancedanimation.IAnimationVariableSlotDescriptor;
import zombie.core.skinnedmodel.advancedanimation.IAnimationVariableSource;
import zombie.core.skinnedmodel.visual.BaseVisual;
import zombie.core.skinnedmodel.visual.IHumanVisual;
import zombie.core.skinnedmodel.visual.ItemVisuals;
import zombie.inventory.InventoryItem;
import zombie.inventory.ItemContainer;
import zombie.inventory.types.HandWeapon;
import zombie.iso.IsoCell;
import zombie.iso.IsoDirections;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoMovingObject;
import zombie.iso.Vector2;
import zombie.iso.objects.IsoThumpable;
import zombie.iso.objects.IsoWindow;
import zombie.iso.objects.IsoWindowFrame;
import zombie.network.GameClient;
import zombie.network.GameServer;
import zombie.pathfind.Path;
import zombie.pathfind.PathFindBehavior2;
import zombie.scripting.objects.ItemBodyLocation;
import zombie.vehicles.BaseVehicle;

public abstract class IsoGameCharacter extends IsoMovingObject implements IAnimationVariableSource, Mover {
    protected IsoGameCharacter() { super(); }
    public IsoGameCharacter(IsoCell cell, float x, float y, float z) { super(); }

    private boolean updateModelTextures;
    private float haloDispTime;
    private zombie.ui.TextDrawObject haloNote;

    private BodyDamage bodyDamage;
    private final CharacterInputComponent input = new CharacterInputComponent();
    public CharacterInputComponent getCharacterInputComponent() { return input; }
    public boolean isAnyAimKeyDown() { return input.isAimKeyDown() || input.isPrecisionAimKeyDown(); }
    public boolean isForceAim() { return input.isForceAim(); }
    public boolean isPerformingHostileAnimation() { return isAttacking() || getVariableBoolean("isShove"); }
    protected ClothingWetness clothingWetness;
    private WornItems wornItems;
    private AttachedItems attachedItems;
    private InventoryItem pendingPrimaryHand;
    private InventoryItem pendingSecondaryHand;
    private StateMachineComponent stateMachine;
    private NativeAnimation.Variables animationVariables;
    private ActionContext actionContext;
    private PathFindBehavior2 pathfinding;
    private Stats stats;
    private Moodles moodles;
    private XP xp;
    private RagdollController ragdollController;
    private boolean criticalHit;
    private IsoGameCharacter attackedBy;
    private boolean handItemShouldSendToClients;
    private java.util.LinkedHashMap<Perk, Integer> stagedSkills;
    private java.util.IdentityHashMap<State.Param<?>, Object> stateParameters;

    private PlayerState state() { return NativeActors.stateFor(this); }

    private NativeAnimation.Variables animationVariables() {
        if (animationVariables == null) animationVariables = new NativeAnimation.Variables(this);
        return animationVariables;
    }

    protected final void publishAnimationVariables() {
        if (animationVariables != null) animationVariables.publish();
    }

    public void preupdate() { publishAnimationVariables(); }
    public void debugRenderLast() {}
    public void Kill(IsoGameCharacter killer, HandWeapon weapon, boolean b, CharacterDiedListener listener) {}

    @Override public IAnimationVariableSlot getVariable(AnimationVariableHandle handle) {
        return animationVariables().getVariable(handle);
    }
    @Override public IAnimationVariableSlot getVariable(String name) {
        return animationVariables().getVariable(name);
    }
    @Override public String getVariableString(String name) { return animationVariables().getVariableString(name); }
    @Override public float getVariableFloat(String name, float fallback) {
        return animationVariables().getVariableFloat(name, fallback);
    }
    @Override public boolean getVariableBoolean(String name) { return animationVariables().getVariableBoolean(name); }
    @Override public boolean getVariableBoolean(String name, boolean fallback) {
        return animationVariables().getVariableBoolean(name, fallback);
    }
    @Override public Iterable<IAnimationVariableSlot> getGameVariables() {
        return animationVariables().getGameVariables();
    }
    public IAnimationVariableSlot setVariable(String name, boolean value) { return animationVariables().set(name, value); }
    public IAnimationVariableSlot setVariable(String name, float value) { return animationVariables().set(name, value); }
    public IAnimationVariableSlot setVariable(String name, int value) { return animationVariables().set(name, value); }
    public IAnimationVariableSlot setVariable(String name, String value) { return animationVariables().set(name, value); }
    public void setVariable(String name, CallbackGetStrongTyped getter, CallbackSetStrongTyped setter,
                            IAnimationVariableSlotDescriptor descriptor) {
        animationVariables().bindBoolean(name, getter, setter, descriptor);
    }
    public void clearVariable(String name) { animationVariables().clear(name); }
    public void reportEvent(String event) { animationVariables().reportEvent(event); }

    public void playEmote(String emote) {
        if (emote == null || emote.isBlank()) return;
        setVariable("emote", emote);
        setVariable("EmotePlaying", true);
        reportEvent("EventEmote");
    }

    public float getX() { return state().x(); }
    public float getY() { return state().y(); }
    public float getZ() { return state().z(); }
    public int getXi() { return (int) Math.floor(getX()); }
    public int getYi() { return (int) Math.floor(getY()); }
    public int getZi() { return (int) Math.floor(getZ()); }
    public float getForwardDirectionX() { return state().forwardX(); }
    public float getForwardDirectionY() { return state().forwardY(); }

    public void DoFootstepSound(float volume) {
        if (!Float.isFinite(volume) || volume <= 0.f || this instanceof IsoPlayer player && player.isGhostMode()) return;
        var square = getCurrentSquare();
        if (square == null) return;
        int radius = (int) Math.ceil(volume * 14.f);
        if (square.getRoom() != null) radius /= 2;
        if (radius > 0) WorldSoundManager.instance.addSound(this, square.getX(), square.getY(), square.getZ(), radius, radius);
    }
    public float getHealth() { return state().health(); }
    public boolean isDead() { return state().dead(); }
    public boolean isAlive() { return !isDead(); }
    public boolean isAnimal() { return false; }
    public boolean isAsleep() { return state().asleep(); }
    public BaseVehicle getVehicle() { return NativeActors.vehicleFor(this); }
    public void setVehicle(BaseVehicle vehicle) { }
    public void ProcessSay(String line, float r, float g, float b, float a, int font, String preset) { }
    public float calculateSneakLimpSpeedScale() { return 1.0f; }
    public BaseVisual getVisual() { throw new RuntimeException("subclasses must implement this"); }
    public void resetModelNextFrame() {
        throw new UnsupportedOperationException("This character has no native model reset binding");
    }
    public BodyDamage getBodyDamage() {
        if (this != NativeActors.playerInstance() && !(this instanceof IsoSurvivor)) return null;
        if (bodyDamage == null) bodyDamage = new BodyDamage(this);
        return bodyDamage;
    }
    public KahluaTable getModData() { return NativeLua.playerModData(state().world()); }

    public int getMaxWeight() {
        ItemContainer inventory = getInventory();
        return inventory == null ? 0 : inventory.getCapacity();
    }

    public ClothingWetness getClothingWetness() {
        if (clothingWetness == null) clothingWetness = new ClothingWetness(this);
        return clothingWetness;
    }

    public ItemContainer getInventory() {
        return this instanceof IsoPlayer player ? NativeTransactions.playerInventory(player) : null;
    }

    public void initWornItems(String groupName) {
        var group = BodyLocations.getGroup(groupName);
        if (wornItems != null && wornItems.getBodyLocationGroup() == group)
            return;
        String[] names = NativeSurvivorEquipment.bodyLocations();
        if (names != null) {
            for (String name : names)
                group.getOrCreateLocation(ItemBodyLocation.register(name));
        }
        wornItems = new WornItems(group, this);
    }

    public void initAttachedItems(String groupName) {
        var group = AttachedLocations.getGroup(groupName);
        if (attachedItems != null && attachedItems.getGroup() == group)
            return;
        String[] names = NativeSurvivorEquipment.attachmentLocations();
        if (names != null) {
            for (String name : names) {
                var location = group.getOrCreateLocation(name);
                if (location.getAttachmentName() == null)
                    location.setAttachmentName(name);
            }
        }
        attachedItems = new AttachedItems(group, this);
    }

    public WornItems getWornItems() {
        if (wornItems == null && (this instanceof IsoSurvivor || this instanceof IsoPlayer && !isAnimal()))
            initWornItems("Human");
        return wornItems;
    }

    public AttachedItems getAttachedItems() {
        if (attachedItems == null && (this instanceof IsoSurvivor || this instanceof IsoPlayer && !isAnimal()))
            initAttachedItems("Human");
        return attachedItems;
    }

    public InventoryItem getWornItem(ItemBodyLocation location) { return getWornItems().getItem(location); }
    public void setWornItem(ItemBodyLocation location, InventoryItem item) { getWornItems().setItem(location, item); }
    public void setWornItem(ItemBodyLocation location, InventoryItem item, boolean notify) {
        setWornItem(location, item);
        if (notify) onWornItemsChanged();
    }
    public void removeWornItem(InventoryItem item) { getWornItems().remove(item); }
    public void removeWornItem(InventoryItem item, boolean notify) {
        removeWornItem(item);
        if (notify) onWornItemsChanged();
    }
    public void clearWornItems() { getWornItems().clear(); }
    public InventoryItem getAttachedItem(String location) { return getAttachedItems().getItem(location); }
    public void setAttachedItem(String location, InventoryItem item) { getAttachedItems().setItem(location, item); }

    public String overridePrimaryHandModel;
    public String overrideSecondaryHandModel;
    protected final Stack<BaseAction> characterActions = new Stack<>();

    /** Snapshot of the local Lua action followed by any Java-owned actions.
     * Never retain a player action or its item handles across a world change. */
    public Stack<BaseAction> getCharacterActions() {
        if (!(this instanceof IsoPlayer player) || !player.isLocalPlayer()) return characterActions;
        var owner = NativeSurvivorEquipment.owner(this);
        if (owner == null) return characterActions;
        Object[] hands = NativeLua.playerActionHands(owner.world());
        if (hands == null) return characterActions;
        var current = new BaseAction(this);
        if (Boolean.TRUE.equals(hands[0]))
            current.setOverrideHandModelsObject(hands[1] != null ? hands[1] : hands[3],
                hands[2] != null ? hands[2] : hands[4], false);
        var result = new Stack<BaseAction>();
        result.push(current);
        result.addAll(characterActions);
        return result;
    }

    public InventoryItem getPrimaryHandItem() { return hand(false); }
    public InventoryItem getSecondaryHandItem() { return hand(true); }
    public void setPrimaryHandItem(InventoryItem item) {
        if (hand(false, item) && this instanceof IsoPlayer)
            LuaEventManager.triggerEvent("OnEquipPrimary", this, item);
    }

    public void setSecondaryHandItem(InventoryItem item) {
        if (hand(true, item) && this instanceof IsoPlayer)
            LuaEventManager.triggerEvent("OnEquipSecondary", this, item);
    }

    public HandWeapon getUseHandWeapon() {
        if (getPrimaryHandItem() instanceof HandWeapon equipped) return equipped;
        return this instanceof IsoLivingCharacter living ? living.bareHands : null;
    }

    public boolean isCriticalHit() { return criticalHit; }
    public void setCriticalHit(boolean value) { criticalHit = value; }
    public IsoGameCharacter getAttackedBy() { return attackedBy; }
    public void setAttackedBy(IsoGameCharacter attacker) { attackedBy = attacker; }
    public boolean isGodMod() { return NativeHumanCombat.ignoresDamage(this); }
    public boolean isInvincible() { return isGodMod(); }

    public void applyDamage(float amount) { NativeHumanCombat.damage(this, amount); }

    private final CharacterSoundEmitter emitter = new CharacterSoundEmitter(this);
    public BaseCharacterSoundEmitter getEmitter() { return emitter; }
    public long playSound(String name) { return emitter.playSound(name); }

    public float Hit(HandWeapon weapon, IsoGameCharacter attacker, float damage, boolean ignoreDamage, float rangeFactor) {
        return Hit(weapon, attacker, damage, ignoreDamage, rangeFactor, false);
    }

    public float Hit(HandWeapon weapon, IsoGameCharacter attacker, float damage, boolean ignoreDamage,
                     float rangeFactor, boolean replicated) {
        if (weapon == null || attacker == null || attacker == this || !Float.isFinite(damage) || damage < 0.f ||
                !Float.isFinite(rangeFactor) || rangeFactor < 0.f || isDead() || isInvincible()) return 0.f;
        LuaEventManager.triggerEvent("OnWeaponHitCharacter", attacker, this, weapon, damage);
        LuaEventManager.triggerEvent("OnPlayerGetDamage", this, "WEAPONHIT", damage);
        float lost = NativeHumanCombat.hit(this, attacker, weapon, damage, rangeFactor, ignoreDamage, replicated);
        if (!Float.isFinite(lost)) return 0.f;
        setAttackedBy(attacker);
        return lost;
    }

    private InventoryItem hand(boolean secondary) {
        var owner = NativeSurvivorEquipment.owner(this);
        if (owner != null) return owner.hand(secondary);
        return secondary ? pendingSecondaryHand : pendingPrimaryHand;
    }

    private boolean hand(boolean secondary, InventoryItem item) {
        var owner = NativeSurvivorEquipment.owner(this);
        if (owner == null) {
            if (this instanceof IsoSurvivor survivor && survivor.getCell() != null) {
                var previous = secondary ? pendingSecondaryHand : pendingPrimaryHand;
                if (secondary) pendingSecondaryHand = item;
                else pendingPrimaryHand = item;
                return previous != item;
            }
            if (item == null) return false;
        }
        var previous = owner == null ? null : owner.hand(secondary);
        if (owner == null || !owner.setHandItem(secondary, item))
            throw new IllegalStateException("The fork rejected this held item");
        return previous != item;
    }

    public void OnEquipmentUpdated() {
        var owner = NativeSurvivorEquipment.owner(this);
        if (owner != null && !owner.refresh())
            throw new IllegalStateException("Native equipment changes require the simulation thread");
    }

    public void onWornItemsChanged() { OnEquipmentUpdated(); }

    public ItemVisuals getItemVisuals() {
        var visuals = new ItemVisuals();
        getItemVisuals(visuals);
        return visuals;
    }

    public void getItemVisuals(ItemVisuals out) {
        WornItems worn = getWornItems();
        if (worn == null) out.clear();
        else worn.getItemVisuals(out);
    }

    private static final String OUTFIT_KEY = "PZREBridge.NamedOutfit";

    public String getOutfitName() {
        if (this instanceof IHumanVisual human && human.getHumanVisual().getOutfit() != null)
            return human.getHumanVisual().getOutfit().getName();
        if (!(this instanceof IsoSurvivor) || getCell() == null) return null;
        Object saved = getModData().rawget(OUTFIT_KEY);
        return saved instanceof String name ? name : null;
    }

    public void dressInNamedOutfit(String name) {
        if (!(this instanceof IHumanVisual character) || name == null || name.isBlank()) return;
        var model = character.getHumanVisual();
        var before = model.getOutfit();
        var visuals = new ItemVisuals();
        model.setOutfit(null);
        model.dressInNamedOutfit(name, visuals);
        if (model.getOutfit() == null) {
            model.setOutfit(before);
            return;
        }
        try {
            getWornItems().setFromItemVisuals(visuals);
        } catch (RuntimeException | Error failure) {
            model.setOutfit(before);
            throw failure;
        }
        getModData().rawset(OUTFIT_KEY, model.getOutfit().getName());
        onWornItemsChanged();
        resetModelNextFrame();
    }

    void publishStagedEquipment(NativeSurvivorEquipment.Owner owner) {
        if (wornItems != null) wornItems.publish(owner);
        if (attachedItems != null) attachedItems.publish(owner);
        if (pendingPrimaryHand != null && !owner.setHandItem(false, pendingPrimaryHand))
            throw new IllegalStateException("The fork rejected the survivor's staged primary hand");
        if (pendingSecondaryHand != null && !owner.setHandItem(true, pendingSecondaryHand))
            throw new IllegalStateException("The fork rejected the survivor's staged secondary hand");
    }

    void finishStagedEquipment() {
        pendingPrimaryHand = pendingSecondaryHand = null;
        if (wornItems != null) wornItems.finishStaging();
        if (attachedItems != null) attachedItems.finishStaging();
    }

    public IsoCell getCell() {
        state();
        return IsoCell.getInstance();
    }

    @Override public IsoGridSquare getCurrentSquare() {
        PlayerState current = state();
        IsoCell cell = IsoCell.getInstance();
        return cell == null ? null : cell.getGridSquare((int) Math.floor(current.x()),
                (int) Math.floor(current.y()), (int) Math.floor(current.z()));
    }

    public IsoDirections getDir() {
        PlayerState current = state();
        return IsoDirections.fromAngle(current.forwardX(), current.forwardY());
    }

    public void exert(float amount) {
        NativeActors.exert(this, amount);
    }

    public final StateMachineComponent getStateMachineComponent() {
        if (stateMachine == null) stateMachine = new StateMachineComponent(this);
        return stateMachine;
    }

    public ActionContext getActionContext() {
        if (actionContext == null) actionContext = new ActionContext(this);
        return actionContext;
    }

    public State getCurrentState() { return getStateMachineComponent().current(); }

    public void changeState(State state) {
        if (state == getStateMachineComponent().getDefaultState() ||
                state == zombie.ai.states.GenericDefaultState.instance()) {
            getStateMachineComponent().setDefaultState();
            return;
        }
        throw new UnsupportedOperationException("This state requires a native character action");
    }

    @SuppressWarnings("unchecked")
    public <T> T get(State.Param<T> key) {
        return stateParameters == null ? null : (T) stateParameters.get(key);
    }

    public <T> void setStateParameter(State.Param<T> key, T value) {
        if (value == null) {
            if (stateParameters != null) stateParameters.remove(key);
        } else {
            if (stateParameters == null) stateParameters = new java.util.IdentityHashMap<>();
            stateParameters.put(key, value);
        }
    }

    public PathFindBehavior2 getPathFindBehavior2() {
        if (pathfinding == null) pathfinding = new PathFindBehavior2(this);
        return pathfinding;
    }

    public AStarPathFinderResult getFinder() { return getPathFindBehavior2().finder(); }
    public Path getPath2() { return pathfinding == null ? null : pathfinding.path(); }
    public boolean hasPath() { return getPath2() != null; }
    public boolean isTraveling() { return pathfinding != null && pathfinding.hasMovement(); }
    public boolean isPathing() { return isTraveling(); }
    public void setPath2(Path replacement) {
        if (replacement == null) {
            if (pathfinding != null) pathfinding.cancel();
        } else if (replacement.getLastNode() != null) {
            var endpoint = replacement.getLastNode();
            getPathFindBehavior2().pathToLocationF(endpoint.x, endpoint.y, endpoint.z);
        }
    }
    public void setPathing(boolean enabled) { if (!enabled && pathfinding != null) pathfinding.cancel(); }
    public void StopAllActionQueueWalking() { if (pathfinding != null) pathfinding.cancel(); }

    public int nativeTraversalState() {
        var body = NativeSurvivorEquipment.owner(this);
        return body == null ? 0 : NativeTraversal.state(body.world(), body.id());
    }

    public void clearTraversalEvent(int kind) {
        var body = NativeSurvivorEquipment.owner(this);
        if (body != null) NativeTraversal.clearPending(body.world(), body.id(), kind);
        if (kind == 0 || kind == NativeTraversal.OPEN_WINDOW) setStateParameter(OpenWindowState.WINDOW, null);
    }

    public boolean isClimbing() {
        return hasActorStatus(NativeTraversal.CLIMBING);
    }

    public boolean isOnFloor() {
        return hasActorStatus(NativeTraversal.ON_FLOOR);
    }

    public final boolean isFalling() { return hasActorStatus(NativeTraversal.FALLING); }
    public boolean isGettingUp() { return hasActorStatus(NativeTraversal.GETTING_UP); }
    public boolean isKnockedDown() { return hasActorStatus(NativeTraversal.KNOCKED_DOWN); }

    public boolean canRagdoll() {
        if (GameClient.client || GameServer.server || !Core.getInstance().getOptionUsePhysicsHitReaction()) return false;
        return this == NativeActors.playerInstance() && getVehicle() == null;
    }

    public void onRagdollSimulationStarted() {
        if (ragdollController == null) ragdollController = new RagdollController(this);
    }

    public RagdollController getRagdollController() { return ragdollController; }
    public boolean isRagdoll() { return isRagdollSimulationActive(); }
    public boolean isRagdollSimulationActive() {
        return ragdollController != null && ragdollController.isSimulationActive();
    }

    public void releaseRagdollController() {
        if (ragdollController != null) ragdollController.onReleased();
        ragdollController = null;
    }
    public boolean getIgnoreMovement() { return hasActorStatus(NativeTraversal.IGNORES_MOVEMENT); }
    public boolean isAiming() { return hasActorStatus(NativeTraversal.AIMING); }
    public boolean isAimAtFloor() { return hasActorStatus(NativeTraversal.AIM_AT_FLOOR); }
    public boolean isAttacking() { return hasActorStatus(NativeTraversal.ATTACKING); }
    public boolean isPerformingShoveAnimation() { return hasActorStatus(NativeTraversal.SHOVE_ANIMATION); }
    public boolean isRangedWeaponEmpty() { return hasActorStatus(NativeTraversal.RANGED_WEAPON_EMPTY); }
    public boolean hasTimedActions() { return hasActorStatus(NativeTraversal.TIMED_ACTIONS); }

    protected final boolean hasActorStatus(int flag) {
        int status = NativeActors.actorStatus(this);
        if (status >= 0) return (status & flag) != 0;
        var body = NativeSurvivorEquipment.owner(this);
        if (body == null) return false;
        try {
            return (NativeTraversal.actorStatus(body.world(), body.id()) & flag) != 0;
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
    }

    public void climbOverFence(IsoDirections direction) {
        var body = NativeSurvivorEquipment.owner(this);
        if (body == null || direction == null) return;
        Vector2 offset = direction.ToVector();
        NativeTraversal.queueFence(body.world(), body.id(), Math.round(offset.x), Math.round(offset.y));
    }

    public void climbThroughWindow(IsoWindow window) { queueWindow(window, false); }
    public void climbThroughWindow(IsoWindow window, Integer previousState) { climbThroughWindow(window); }
    public void climbThroughWindow(IsoThumpable window) { if (window != null) window.climbThrough(this); }
    public void climbThroughWindow(IsoThumpable window, Integer previousState) { climbThroughWindow(window); }
    public void climbThroughWindow(IsoObject window) {}
    public void climb() {}
    public void climbDown() {}
    public void climbIdleLadder() {}

    public void climbThroughWindowFrame(IsoWindowFrame frame) {
        var body = NativeSurvivorEquipment.owner(this);
        var square = frame == null ? null : frame.getSquare();
        if (body != null && square != null && body.world() == square.nativeWorldRevision())
            NativeTraversal.queueFrame(body.world(), body.id(), square.getX(), square.getY(), square.getZ(), frame.isNorth());
    }

    public void openWindow(IsoWindow window) {
        if (window != null && !window.IsOpen()) toggleWindow(window);
    }

    public void toggleWindow(IsoWindow window) {
        if (queueWindow(window, true)) setStateParameter(OpenWindowState.WINDOW, window);
    }

    private boolean queueWindow(IsoWindow window, boolean toggle) {
        var body = NativeSurvivorEquipment.owner(this);
        var square = window == null ? null : window.getSquare();
        return body != null && square != null && body.world() == square.nativeWorldRevision() &&
                NativeTraversal.queueWindow(body.world(), body.id(), square.getX(), square.getY(), square.getZ(),
                        window.isNorth(), toggle);
    }

    public boolean isRunning() { return movementFlag(NativeTraversal.RUNNING); }
    public boolean isSprinting() { return movementFlag(NativeTraversal.SPRINTING); }
    public boolean isSneaking() { return movementFlag(NativeTraversal.CROUCHING); }
    public boolean isMoving() { return movementFlag(NativeTraversal.MOVING); }
    public void setRunning(boolean value) { movementFlag(NativeTraversal.RUNNING, value); }
    public void setSprinting(boolean value) { movementFlag(NativeTraversal.SPRINTING, value); }
    public void setIgnoreMovement(boolean value) { movementFlag(NativeTraversal.IGNORE_MOVEMENT, value); }
    public void setSneaking(boolean value) { movementFlag(NativeTraversal.CROUCHING, value); }
    public void setMoving(boolean value) { movementFlag(NativeTraversal.MOVING, value); }

    private boolean movementFlag(int flag) {
        int status = NativeActors.actorStatus(this);
        if (status >= 0) {
            int bit = switch (flag) {
                case NativeTraversal.RUNNING -> NativeTraversal.IS_RUNNING;
                case NativeTraversal.SPRINTING -> NativeTraversal.IS_SPRINTING;
                case NativeTraversal.IGNORE_MOVEMENT -> NativeTraversal.IGNORES_MOVEMENT;
                case NativeTraversal.MOVING -> NativeTraversal.IS_MOVING;
                case NativeTraversal.CROUCHING -> NativeTraversal.IS_SNEAKING;
                default -> 0;
            };
            return (status & bit) != 0;
        }
        var body = NativeSurvivorEquipment.owner(this);
        if (body == null) return false;
        try {
            return NativeTraversal.movementFlag(body.world(), body.id(), flag);
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
    }

    private void movementFlag(int flag, boolean value) {
        var body = NativeSurvivorEquipment.owner(this);
        if (body != null) {
            try { NativeTraversal.setMovementFlag(body.world(), body.id(), flag, value); } catch (UnsatisfiedLinkError ignored) {}
        }
    }

    public Stats getStats() {
        if (stats == null) stats = new Stats(this);
        return stats;
    }

    public NetworkCharacterAI getNetworkCharacterAI() { return null; }

    public boolean Eat(InventoryItem food) { return Eat(food, 1f, false); }

    public boolean Eat(InventoryItem food, float fraction) { return Eat(food, fraction, false); }

    public boolean Eat(InventoryItem food, float fraction, boolean useUtensil) {
        var owner = NativeSurvivorEquipment.owner(this);
        return owner != null && food != null && food.belongsToWorld(owner.world()) &&
                !isDead() && NativeCharacterVitals.eat(owner.world(), owner.id(), food.getID(), fraction);
    }

    public Moodles getMoodles() {
        if (moodles == null) moodles = new Moodles(this);
        return moodles;
    }

    public XP getXp() {
        if (xp == null) xp = new XP(this);
        return xp;
    }

    public int getPerkLevel(Perk perk) {
        var owner = NativeSurvivorEquipment.owner(this);
        if (owner == null) return stagedSkills == null ? 0 : stagedSkills.getOrDefault(perk, 0);
        return Math.max(0, NativeCharacterVitals.level(owner.world(), owner.id(), perk.getId()));
    }

    public void setPerkLevelDebug(Perk perk, int value) {
        if (perk == null || perk == Perks.None || perk == Perks.MAX) return;
        int level = Math.max(0, Math.min(20, value));
        var owner = NativeSurvivorEquipment.owner(this);
        if (owner != null) {
            if (!NativeCharacterVitals.setLevel(owner.world(), owner.id(), perk.getId(), level))
                throw new IllegalArgumentException("No native skill for " + perk.getId());
        } else if (this instanceof IsoSurvivor) {
            if (stagedSkills == null) stagedSkills = new java.util.LinkedHashMap<>();
            stagedSkills.put(perk, level);
        }
    }

    void materializeVitals(long world, long id, boolean restored) {
        if (stats != null) stats.materialize(world, id, restored);
        if (!restored && stagedSkills != null) {
            for (var entry : stagedSkills.entrySet())
                NativeCharacterVitals.setLevel(world, id, entry.getKey().getId(), entry.getValue());
        }
    }

    void finishVitals() {
        if (stats != null) stats.finishMaterialize();
        stagedSkills = null;
    }

    public void die() {}

    public void Kill(IsoGameCharacter killer) {}

    public void renderShadow(float x, float y, float z) {}

    public void render(float x, float y, float z, ColorInfo color, boolean outlined, boolean occluded, Shader shader) {
        isAlphaAndTargetZero();
        isAlphaZero();
    }

    public boolean isAlphaAndTargetZero() { return false; }
    public boolean isAlphaZero() { return false; }

    public Vector2 getDeferredMovement(Vector2 result) {
        return result == null ? new Vector2(0f, 0f) : result;
    }

    public boolean isAnimationUpdatingThisFrame() { return false; }

    public class XP {
        private final IsoGameCharacter character;

        public XP(IsoGameCharacter character) { this.character = character; }

        public float getXP(Perk perk) {
            var owner = NativeSurvivorEquipment.owner(character);
            if (owner == null) return 0f;
            float value = NativeCharacterVitals.xp(owner.world(), owner.id(), perk.getId());
            return Float.isFinite(value) ? value : 0f;
        }

        public void AddXP(Perk perk, float amount) { award(perk, amount, true); }
        public void AddXP(Perk perk, float amount, boolean showHalo) { award(perk, amount, true); }
        public void AddXP(Perk perk, float amount, boolean showHalo, boolean applyMultiplier) {
            award(perk, amount, applyMultiplier);
        }
        public void AddXP(Perk perk, float amount, boolean showHalo, boolean applyMultiplier, boolean triggerEvent) {
            award(perk, amount, applyMultiplier);
        }
        public void AddXPNoMultiplier(Perk perk, float amount) { award(perk, amount, false); }
        public void setXPToLevel(Perk perk, int level) { character.setPerkLevelDebug(perk, level); }
        public void load(java.nio.ByteBuffer input, int worldVersion) {}
        public void save(java.nio.ByteBuffer output) {}

        private void award(Perk perk, float amount, boolean applyMultiplier) {
            var owner = NativeSurvivorEquipment.owner(character);
            if (owner == null || !NativeCharacterVitals.award(owner.world(), owner.id(), perk.getId(), amount, applyMultiplier))
                throw new IllegalStateException("Skill experience requires a native actor and supported perk");
        }
    }

    public static class Location {
        public Location() { }
    }

    public static class TorchInfo {
        public TorchInfo() { }
    
        public float angleX;
        public float angleY;
        public float b;
        public boolean cone;
        public float dist;
        public float dot;
        public int focusing;
        public float g;
        public int id;
        public float r;
        public float strength;
        public float x;
        public float y;
        public float z;
}

    public boolean isStrafing() { return false; }
    public float getLookAngleRadians() { return (float) Math.atan2(getForwardDirectionY(), getForwardDirectionX()); }
    public float getAnimationTimeDelta() { return 0; }
    public void updateAnimPlayer(zombie.core.skinnedmodel.animation.AnimationPlayer p0) {  }

    public zombie.iso.sprite.IsoSprite legsSprite;
    public zombie.iso.IsoLightSource onFireLightSource;
    public zombie.core.skinnedmodel.model.ModelInstance primaryHandModel;
    public void checkUpdateModelTextures() {  }
    public void clearHitInfo() {  }
    public java.util.ArrayList getActiveLightItems(java.util.ArrayList p0) { return null; }
    public float getAimOriginPosX() { return 0; }
    public float getAimOriginPosY() { return 0; }
    public float getAimOriginPosZ() { return 0; }
    public float getAimingDelay() { return 0; }
    public zombie.core.skinnedmodel.animation.AnimationPlayer getAnimationPlayer() { return null; }
    public zombie.network.fields.hit.AttackVars getAttackVars() { return null; }
    public zombie.core.physics.BallisticsController getBallisticsController() { return null; }
    private final zombie.chat.ChatElement chatElement = new zombie.chat.ChatElement();
    private final zombie.ai.StateMachine aiStateMachine = new zombie.ai.StateMachine();
    private final java.util.ArrayList hitInfoList = new java.util.ArrayList();

    public float getBeenMovingFor() { return 0; }
    public zombie.chat.ChatElement getChatElement() { return chatElement; }
    public java.lang.String getCurrentActionContextStateName() { return ""; }
    public float getDirectionAngleRadians() {
        PlayerState current = state();
        return (float) Math.atan2(current.forwardY(), current.forwardX());
    }
    public float getDotWithForwardDirection(float p0, float p1) { return 0; }
    public zombie.inventory.types.Radio getEquipedRadio() { return null; }
    public float getFallTime() { return 0; }
    public zombie.iso.Vector2 getForwardDirection() {
        PlayerState current = state();
        return new zombie.iso.Vector2(current.forwardX(), current.forwardY());
    }
    public float getHaloTimerCount() { return 0; }
    public java.util.ArrayList getHitInfoList() { return hitInfoList; }
    public zombie.core.skinnedmodel.model.ModelInstance getModelInstance() { return null; }
    public zombie.ai.StateMachine getStateMachine() { return aiStateMachine; }
    public zombie.core.skinnedmodel.model.ModelInstanceTextureCreator getTextureCreator() { return null; }
    public boolean hasActiveModel() { return false; }
    public boolean hasAnimationPlayer() { return false; }
    public boolean hasTrait(zombie.scripting.objects.CharacterTrait p0) { return false; }
    public boolean isCurrentState(zombie.ai.State p0) { return false; }
    public boolean isDoStomp() { return false; }
    public boolean isInARoom() { return false; }
    public boolean isInvisible() { return false; }
    public boolean isLocal() { return true; }
    public boolean isOnFire() { return false; }
    public boolean isPerformingAttackAnimation() { return false; }
    public boolean isProne() { return false; }
    public boolean isSeatedInVehicle() { return false; }
    public boolean isZombie() { return false; }
    public void teleportTo(int p0, int p1, int p2) {  }
    public void updateHasTargetFlag() {  }
}
