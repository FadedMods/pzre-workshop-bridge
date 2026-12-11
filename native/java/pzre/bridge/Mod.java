package pzre.bridge;

/** A Java plugin declared by Pzre-Entrypoint in its JAR manifest. */
public interface Mod {
    void onGameBoot() throws Exception;
}
