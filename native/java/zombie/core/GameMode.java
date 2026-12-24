package zombie.core;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public class GameMode {
    public static final GameMode APOCALYPSE = new GameMode("Apocalypse", true);
    public static final GameMode OUTBREAK = new GameMode("Outbreak", true);
    public static final GameMode EXTINCTION = new GameMode("Extinction", true);
    public static final GameMode RISING = new GameMode("Rising", true);
    public static final GameMode SANDBOX = new GameMode("Sandbox", true);
    public static final GameMode CHALLENGES = new GameMode("Challenges", true);
    public static final GameMode TUTORIAL = new GameMode("Tutorial", true);
    public static final GameMode MULTIPLAYER = new GameMode("Multiplayer", true);
    public static final GameMode A_REALLY_CDDA = new GameMode("A Really CD DA", true);
    public static final GameMode WINTER_IS_COMING = new GameMode("Winter is Coming", true);
    public static final GameMode TWENTY_HEIGHT_MINUTES_LATER = new GameMode("28 Minutes Later", true);
    public static final GameMode TOP_OF_THE_WORLD = new GameMode("Top of the World", true);
    public static final GameMode IN_THE_WOODS = new GameMode("In the Woods", true);
    public static final GameMode THE_BUNKER = new GameMode("The Bunker", true);

    private final String id;
    private final String title;
    private final String description;
    private final String thumbnail;
    private final String video;
    private final boolean displayed;

    private GameMode(String id, boolean displayed) {
        this.id = id;
        this.title = id;
        this.description = "";
        this.thumbnail = "";
        this.video = "";
        this.displayed = displayed;
    }

    public String getTitle() { return title; }
    public String getDescription() { return description; }
    public String getThumbnail() { return thumbnail; }
    public String getVideo() { return video; }
    @Override public String toString() { return id; }
}
