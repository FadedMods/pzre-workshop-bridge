package zombie.ai.states;

import zombie.ai.State;
import zombie.characters.IsoGameCharacter;
import zombie.iso.objects.IsoWindow;

public final class OpenWindowState extends State {
    public static final Param<IsoWindow> WINDOW = new Param<>();
    private static final OpenWindowState instance = new OpenWindowState();
    private OpenWindowState() { super(true, false, true, true); }
    public static OpenWindowState instance() { return instance; }

    @Override public void enter(IsoGameCharacter actor) {
        IsoWindow window = WINDOW.get(actor);
        if (window != null) actor.openWindow(window);
    }

    @Override public void exit(IsoGameCharacter actor) {
        actor.setStateParameter(WINDOW, null);
    }
}
