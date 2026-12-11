import pzre.bridge.Game;
import pzre.bridge.Mod;

public final class HammerWeight implements Mod {
    @Override
    public void onGameBoot() {
        double before = Game.getItemWeight("Base.Hammer");
        Game.setItemWeight("Base.Hammer", before * 0.8);
        System.out.printf("RuntimeJava example: %.2f -> %.2f%n", before, Game.getItemWeight("Base.Hammer"));
    }
}
