package zombie.characters;

/** Network-only actor contract referenced by shared single-player and multiplayer mods. */
public abstract class NetworkCharacterAI {
    public abstract void syncDamage();
    public abstract void updateXpChecker();
}
