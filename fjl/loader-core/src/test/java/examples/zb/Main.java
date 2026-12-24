package examples.zb;

/** Entry point used by the child JVM compatibility smoke test. */
public final class Main {
    public static void main(String[] arguments) {
        int count = Integer.parseInt(System.getProperty("fjl.compat.main.calls", "0"));
        System.setProperty("fjl.compat.main.calls", Integer.toString(count + 1));
    }
}
