import java.util.List;
import java.util.Map;
import riemann.Riemann;

/** Medias de preco por sabor. Run: ./run-test.sh TestRiemann */
public class TestRiemann {
    static final String KEY    = "ak_XXXX.XXXX";
    static final String SERVER = "http://localhost:8080";

    public static void main(String[] args) {
        System.setProperty("riemann.fetch", "../bin/fetch-linux-amd64");

        List<?> data = (List<?>) Riemann.data(KEY, SERVER);
        System.out.println("rows: " + data.size());

        for (String sabor : new String[] {"Pepperoni", "Margherita", "Mussarela"}) {
            double soma = 0;
            int qtd = 0;
            for (Object o : data) {
                Map<?, ?> row = (Map<?, ?>) o;
                if (sabor.equals(row.get("sabor"))) {
                    soma += ((Number) row.get("preco")).doubleValue();
                    qtd++;
                }
            }
            if (qtd > 0) System.out.printf("media %s: %.2f%n", sabor, soma / qtd);
        }
    }
}
