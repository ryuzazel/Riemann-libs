import java.util.List;
import java.util.Map;
import riemann.Riemann;

/** Offline test of every function, against tools/fake-fetch.py (see ../run-offline-tests.sh). */
public class TestApi {
    static void check(boolean ok) { if (!ok) throw new AssertionError(); }

    public static void main(String[] args) {
        String k = "ak_test.ok";
        check(((List<?>) Riemann.data(k, "s")).size() == 2);
        check(Riemann.fetch(k, "s").startsWith("["));
        check(((Map<?, ?>) Riemann.last(k, "s")).get("id").equals(2L));
        try (Riemann.Watcher w = Riemann.watch(k, "s", true, -1)) {
            for (String t : new String[] { "snapshot", "ready", "change", "reset" }) check(w.next(5000).get("type").equals(t));
            check(w.next(100).get("type").equals("idle"));
        }
        try (Riemann.Watcher w = Riemann.watch(k, "s", false, 41)) {
            check(w.next(5000).get("version").equals(41L));
            int[] n = { 0 };
            w.listen(e -> ++n[0] < 2);
            check(n[0] == 2);
        }
        try (Riemann.Watcher w = Riemann.watchLast(k, "s")) {
            try { Thread.sleep(500); } catch (InterruptedException e) { throw new RuntimeException(e); } // a slow consumer
            for (int i = 0; i < 2; i++) check(((Map<?, ?>) w.latest(200)).get("id").equals(3L));
        }
        try { Riemann.watch("ak_bad.x", "s"); check(false); }
        catch (Riemann.RiemannException e) { check(e.getMessage().contains("key revoked")); }
        try (Riemann.Watcher w = Riemann.watch("ak_die.x", "s")) {
            w.next(5000);
            try { w.next(5000); check(false); }
            catch (Riemann.RiemannException e) { check(e.getMessage().contains("key revoked")); }
        }
        System.out.println("Java: OK");
    }
}
