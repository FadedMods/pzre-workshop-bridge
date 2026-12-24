package se.krka.kahlua.vm;

/** Kahlua function prototype consulted by Hive batch gates. */
public class Prototype {
    public int[] code = new int[0];
    public Object[] constants = new Object[0];
    public Prototype[] prototypes = new Prototype[0];
    public int numParams;
    public boolean isVararg;
    public int numUpvalues;
    public int[] lines = new int[0];
    public String filename = "";

    public java.lang.String name;
}
