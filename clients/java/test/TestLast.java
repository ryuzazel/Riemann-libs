import java.util.Map;
import riemann.Riemann;

/** Same as last_example.cnr: only the newest record. Run: ./run-test.sh TestLast */
public class TestLast {
    static final String KEY    = "ak_XXXX.XXXX";
    static final String SERVER = "http://localhost:8080";

    public static void main(String[] args) {
        Map<?, ?> now = (Map<?, ?>) Riemann.last(KEY, SERVER);
        System.out.println("newest right now: id=" + now.get("id") + "  " + now.get("product") + "  price=" + now.get("price"));
    }
}
