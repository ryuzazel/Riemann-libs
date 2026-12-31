import java.util.List;
import java.util.Map;
import riemann.Riemann;

/** Same as watch_example.cnr. RIEMANN_MAX_EVENTS=N stops after N events. Run: ./run-test.sh TestListen */
public class TestListen {
    static final String KEY    = "ak_XXXX.XXXX";
    static final String SERVER = "http://localhost:8080";

    static void print(String label, Object o) {
        Map<?, ?> r = (Map<?, ?>) o;
        System.out.println("  " + label + " id=" + r.get("id") + "  " + r.get("product") + "  price=" + r.get("price"));
    }

    public static void main(String[] args) {
        String max = System.getenv("RIEMANN_MAX_EVENTS");
        int[] left = { max == null ? 0 : Integer.parseInt(max) };
        try (Riemann.Watcher w = Riemann.watch(KEY, SERVER)) {
            System.out.println("subscribed, waiting for changes...");
            w.listen(ev -> {
                if ("change".equals(ev.get("type"))) {
                    List<?> up = (List<?>) ev.get("upsert"), gone = (List<?>) ev.get("removed");
                    System.out.println("version " + ev.get("version") + ": " + up.size() + " new/changed, " + gone.size() + " removed");
                    up.forEach(r -> print("NEW/CHANGED ", r));
                    gone.forEach(r -> print("REMOVED     ", r));
                }
                if ("reset".equals(ev.get("type"))) System.out.println("the data was replaced as a whole: download again if you need it");
                return left[0] == 0 || --left[0] > 0; // false stops listening
            });
        }
    }
}
