package bridgeprobe.cellrender;

import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLPlugin;
import java.util.List;
import pzre.bridge.NativeWorld;
import zombie.iso.IsoCell;

/** Exercises the stock Java render descriptor with a real Mixin on the fork. */
public final class NativeCellRenderPlugin implements FJLPlugin {
    private static IsoCell cell;
    private static IsoCell previous;
    private static Thread renderThread;
    private static int worlds;
    private static int frames;
    private static boolean deliberateCall;
    private static long lastSnapshot;
    private static String receipt;

    @Override
    public void onLoad(FJLContext context) {
        if (IsoCell.getInstance() != null || !NativeWorld.enableCapture() || !NativeWorld.enableCellRendering())
            throw new IllegalStateException("The native cell renderer must be available before the first frame");
        context.getRuntime().export("state", List.of(), args -> state());
    }

    public static boolean beforeRender(IsoCell rendering) {
        if (deliberateCall)
            return false;
        if (rendering != IsoCell.getInstance())
            throw new IllegalStateException("Rendering the wrong native cell");
        if (cell != rendering) {
            previous = cell;
            cell = rendering;
            renderThread = Thread.currentThread();
            frames = 0;
            worlds++;
            receipt = null;
        } else if (renderThread != Thread.currentThread()) {
            throw new IllegalStateException("Native cell changed render threads");
        }
        frames++;
        if (frames == 2) {
            deliberateCall = true;
            try {
                cell.render();
                cell.render();
            } finally {
                deliberateCall = false;
            }
            return true;
        }
        return frames == 3;
    }

    private static String state() {
        if (receipt != null)
            return receipt;
        if (cell == null || frames < 5)
            return "pending";
        if (cell != IsoCell.getInstance() || Thread.currentThread() != renderThread)
            throw new IllegalStateException("Native cell render and gameplay threads disagree");
        rejectDraw(cell);
        if (previous != null)
            rejectDraw(previous);
        var snapshot = NativeWorld.captureAfter(lastSnapshot);
        if (snapshot == null || snapshot.chunks().isEmpty())
            return "pending";
        lastSnapshot = snapshot.sequence();
        receipt = worlds + "|" + frames + "|" + snapshot.sequence();
        return receipt;
    }

    private static void rejectDraw(IsoCell target) {
        deliberateCall = true;
        try {
            target.render();
            throw new AssertionError("IsoCell rendered outside the native draw scope");
        } catch (IllegalStateException expected) {
        } finally {
            deliberateCall = false;
        }
    }
}
