package zombie.characters;

import java.io.IOException;
import java.lang.ref.WeakReference;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Objects;
import java.util.WeakHashMap;
import pzre.bridge.NativeLua;
import pzre.bridge.NativeSurvivors;
import pzre.bridge.NativeSurvivors.Actor;
import se.krka.kahlua.vm.KahluaTable;
import zombie.core.skinnedmodel.visual.BaseVisual;
import zombie.core.skinnedmodel.visual.HumanVisual;
import zombie.core.skinnedmodel.visual.IHumanVisual;
import zombie.iso.IsoCell;

/** A stock survivor handle for the fork's native human actor. */
public final class IsoSurvivor extends IsoLivingCharacter implements IHumanVisual {
    private static final String ECHOES_INSTANCE = "EchoesOfHumanity.Npc.InstanceId";
    private static final WeakHashMap<IsoCell, LinkedHashMap<Long, WeakReference<IsoSurvivor>>> published =
            new WeakHashMap<>();

    private final SurvivorDesc descriptor;
    private final HumanVisual humanVisual;
    private SurvivorAppearance appliedAppearance;

    public IsoSurvivor(IsoCell cell) { this(new SurvivorDesc(), cell, 0f, 0f, 0f, true); }

    public IsoSurvivor(SurvivorDesc descriptor, IsoCell cell, int x, int y, int z) {
        this(descriptor, cell, x, y, z, true);
    }

    public IsoSurvivor(SurvivorDesc descriptor, IsoCell cell, int x, int y, int z, boolean linkDescriptor) {
        this(descriptor, cell, (float) x, (float) y, (float) z, linkDescriptor);
    }

    private IsoSurvivor(SurvivorDesc descriptor, IsoCell cell, float x, float y, float z, boolean linkDescriptor) {
        super(cell, x, y, z);
        this.descriptor = Objects.requireNonNull(descriptor, "descriptor");
        humanVisual = new HumanVisual(this);
        humanVisual.copyFrom(descriptor.getHumanVisual());
        if (linkDescriptor)
            descriptor.setInstance(this);
    }

    public SurvivorDesc getDescriptor() { return descriptor; }
    @Override public boolean isFemale() { return descriptor.isFemale(); }
    @Override public boolean isZombie() { return false; }
    @Override public boolean isSkeleton() { return false; }
    @Override public BaseVisual getVisual() { return getHumanVisual(); }
    @Override public HumanVisual getHumanVisual() { return humanVisual; }
    public String getObjectName() { return "Survivor"; }

    public void save(ByteBuffer buffer, boolean network) throws IOException {
        Actor actor = nativeActor();
        if (network || actor == null)
            throw new IOException("Saving a survivor requires a published single-player actor");
        byte[] nativeState = actor.captureState();
        byte[] equipment = actor.captureEquipment();
        if (nativeState == null || equipment == null)
            throw new IOException("The survivor is outside the current native world frame");
        byte[] metadata = NativeLua.saveObjectModData(getModData());
        if (metadata == null)
            throw new IOException("Could not save the survivor's ModData");
        var identity = SurvivorSave.Descriptor.from(descriptor);
        SurvivorSave.write(buffer, getObjectName(),
                new SurvivorSave.Data(actor.state(), identity, nativeState, equipment, metadata));
    }

    public void load(ByteBuffer input, int worldVersion, boolean network) throws IOException {
        if (network || nativeActor() != null)
            throw new IOException("Loading a survivor requires a staged single-player actor");
        var reader = input.duplicate();
        var saved = SurvivorSave.read(reader);
        if (saved.body().dead()) throw new IOException("A dead survivor cannot enter the active world");
        var metadata = NativeLua.loadObjectModData(saved.modData());
        if (metadata == null) throw new IOException("Could not read the survivor's ModData");
        var staged = stagedModData();
        if (staged != null && staged.rawget(ECHOES_INSTANCE) instanceof String stagedId) {
            Object loadedId = metadata.rawget(ECHOES_INSTANCE);
            if (loadedId != null && !stagedId.equals(loadedId))
                throw new IOException("The saved survivor belongs to a different NPC");
            if (loadedId == null)
                metadata.rawset(ECHOES_INSTANCE, stagedId);
        }
        var appearance = SurvivorAppearance.load(metadata);
        saved.identity().apply(descriptor);
        if (appearance != null)
            appearance.restore(descriptor, getHumanVisual());
        stageSavedBody(saved.body(), saved.nativeState(), saved.equipment(), metadata);
        input.position(reader.position());
    }

    @Override
    public void resetModelNextFrame() {
        requireCell();
        Actor body = nativeActor();
        if (body == null)
            return;
        SurvivorAppearance wanted = SurvivorAppearance.from(getHumanVisual());
        if (wanted.equals(appliedAppearance))
            return;
        if (!NativeSurvivors.canChange(body.world()))
            throw new IllegalStateException("Native survivor appearance requires the simulation thread");
        wanted.refresh(body, getModData());
        appliedAppearance = wanted;
    }

    @Override
    public void addToWorld() {
        requireCell();
        if (nativeActor() != null)
            return;
        publish(restoredActor());
    }

    private Actor restoredActor() {
        KahluaTable staged = stagedModData();
        if (staged == null || !(staged.rawget(ECHOES_INSTANCE) instanceof String identity) || identity.isEmpty())
            return null;
        Actor matching = null;
        for (Actor body : NativeSurvivors.all()) {
            var saved = NativeLua.survivorModData(body.world(), body.id());
            if (identity.equals(saved.rawget(ECHOES_INSTANCE)) && !body.state().dead()) {
                if (matching != null)
                    throw new IllegalStateException("More than one native survivor owns this persisted identity");
                matching = body;
            }
        }
        return matching;
    }

    /** Reuses the durable native body restored for the supplied current-world ID. */
    public static IsoSurvivor reattach(SurvivorDesc descriptor, IsoCell cell, long id) {
        if (cell == null || cell != IsoCell.getInstance())
            return null;
        Actor body = NativeSurvivors.attach(id);
        if (body == null)
            return null;
        var state = body.state();
        if (state.dead())
            return null;
        synchronized (published) {
            IsoSurvivor registered = registeredBody(cell, id);
            if (registered != null)
                return registered;
            var survivor = new IsoSurvivor(descriptor, cell, state.x(), state.y(), state.z(), true);
            survivor.publish(body);
            return survivor;
        }
    }

    private void publish(Actor existing) {
        IsoCell cell = getCell();
        var reference = new WeakReference<>(this);
        synchronized (published) {
            if (existing != null && registeredBody(cell, existing.id()) != null)
                throw new IllegalStateException("The native survivor already has a published Java actor");
            var actors = published.computeIfAbsent(cell, key -> new LinkedHashMap<>());
            if (existing == null) {
                SurvivorAppearance wanted = SurvivorAppearance.from(getHumanVisual());
                wanted.save(getModData());
                materialize(null, wanted::apply);
                appliedAppearance = wanted;
            } else {
                var data = NativeLua.survivorModData(existing.world(), existing.id());
                SurvivorAppearance saved = SurvivorAppearance.load(data);
                if (saved != null)
                    saved.restore(descriptor, getHumanVisual());
                boolean applySaved = saved != null && NativeSurvivors.canChange(existing.world());
                materialize(existing, applySaved ? saved::apply : null);
                if (applySaved)
                    appliedAppearance = saved;
            }
            try {
                actors.put(nativeActor().id(), reference);
            } catch (RuntimeException | Error failure) {
                if (existing == null) {
                    try {
                        super.removeFromWorld();
                    } catch (RuntimeException | Error cleanup) {
                        failure.addSuppressed(cleanup);
                    }
                }
                throw failure;
            }
            publishAnimationVariables();
        }
    }

    private static IsoSurvivor registeredBody(IsoCell cell, long id) {
        var actors = published.get(cell);
        var reference = actors == null ? null : actors.get(id);
        return reference == null ? null : reference.get();
    }

    public static ArrayList<IsoSurvivor> publishedSurvivors(IsoCell cell) {
        var survivors = new ArrayList<IsoSurvivor>();
        if (cell == null || cell != IsoCell.getInstance())
            return survivors;
        synchronized (published) {
            var actors = published.get(cell);
            if (actors == null)
                return survivors;
            var references = actors.values().iterator();
            while (references.hasNext()) {
                IsoSurvivor actor = references.next().get();
                if (actor == null)
                    references.remove();
                else if (actor.isExistInTheWorld())
                    survivors.add(actor);
            }
        }
        return survivors;
    }

    @Override
    public void removeFromWorld() {
        IsoCell cell = getCell();
        Actor previous = nativeActor();
        super.removeFromWorld();
        if (previous != null)
            synchronized (published) {
                var actors = published.get(cell);
                if (actors != null && registeredBody(cell, previous.id()) == this)
                    actors.remove(previous.id());
            }
    }

    public void Despawn() {
        removeFromWorld();
        if (descriptor.getInstance() == this)
            descriptor.setInstance(null);
    }
}
