package zombie.iso.areas;

import java.util.ArrayList;
import java.util.Objects;
import pzre.bridge.NativeActors;
import zombie.characters.Capability;
import zombie.characters.IsoPlayer;
import zombie.iso.IsoGridSquare;
import zombie.network.ServerOptions;

/** Stock SafeHouse queries over the current world's registered base claims. */
public final class SafeHouse {
    private static final ArrayList<SafeHouse> claims = new ArrayList<>();
    private static long worldRevision;

    private final int x, y, w, h;
    private final ArrayList<String> players = new ArrayList<>();
    private final String owner;
    private String title = "Safehouse";

    private SafeHouse(int x, int y, int width, int height, String owner) {
        this.x = x;
        this.y = y;
        this.w = width;
        this.h = height;
        this.owner = Objects.requireNonNull(owner);
    }

    public int getX() { return x; }
    public int getY() { return y; }
    public int getW() { return w; }
    public int getH() { return h; }
    public String getOwner() { return owner; }
    public ArrayList<String> getPlayers() { return players; }
    public String getTitle() { return title; }
    public void setTitle(String title) { this.title = Objects.requireNonNull(title); }
    public void addPlayer(String username) {
        if (username != null && !username.isBlank() && !players.contains(username)) players.add(username);
    }
    public void removePlayer(String username) { players.remove(username); }

    public boolean playerAllowed(String username) {
        return username != null && (owner.equals(username) || players.contains(username));
    }

    private static void selectWorld() {
        var player = NativeActors.localPlayer();
        long revision = player == null ? 0 : player.world();
        if (worldRevision != revision) {
            claims.clear();
            worldRevision = revision;
        }
    }

    public static SafeHouse getSafeHouse(IsoGridSquare square) {
        selectWorld();
        if (square == null || square.nativeWorldRevision() != worldRevision) return null;
        for (var claim : claims) {
            if (square.getX() >= claim.x && (long) square.getX() < (long) claim.x + claim.w &&
                square.getY() >= claim.y && (long) square.getY() < (long) claim.y + claim.h) return claim;
        }
        return null;
    }

    public static SafeHouse addSafeHouse(int x, int y, int width, int height, String username) {
        selectWorld();
        if (width <= 0 || height <= 0 || username == null || username.isBlank()) return null;
        var claim = new SafeHouse(x, y, width, height, username);
        claims.add(claim);
        return claim;
    }

    public static SafeHouse getSafeHouse(int x, int y, int width, int height) {
        selectWorld();
        for (var claim : claims) {
            if (claim.x == x && claim.y == y && claim.w == width && claim.h == height) return claim;
        }
        return null;
    }

    public static void removeSafeHouse(SafeHouse claim) {
        selectWorld();
        claims.remove(claim);
    }

    public static ArrayList<SafeHouse> getSafehouseList() {
        selectWorld();
        return new ArrayList<>(claims);
    }

    public static void clearSafehouseList() {
        claims.clear();
    }

    public static boolean isSafehouseAllowInteract(IsoGridSquare square, IsoPlayer player) {
        if (square == null || player == null) return true;
        SafeHouse claim = getSafeHouse(square);
        var role = player.getRole();
        return claim == null || (role != null && role.hasCapability(Capability.CanGoInsideSafehouses)) ||
            claim.playerAllowed(player.getUsername());
    }

    public static boolean isSafehouseAllowLoot(IsoGridSquare square, IsoPlayer player) {
        return ServerOptions.getInstance().safehouseAllowLoot.getValue() || isSafehouseAllowInteract(square, player);
    }
}
