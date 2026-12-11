package se.krka.kahlua.vm;

public interface Platform {
    double pow(double base, double exponent);
    KahluaTable newTable();
}
