#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>
#include "riemann.hpp"

static const char *KEY = "ak_XXXX.XXXX";
static const char *SERVER = "http://localhost:8080";

int main() try {
  setenv("RIEMANN_FETCH", "../bin/fetch-linux-amd64", 0);

  riemann::Json data = riemann::data(KEY, SERVER);
  const std::size_t n = data.size();
  std::cout << "rows: " << n << "\n" << std::fixed << std::setprecision(2);

  for (const std::string sabor : {"Pepperoni", "Margherita", "Mussarela"}) {
    double soma = 0;
    int qtd = 0;
    for (std::size_t i = 0; i < n; i++) {
      if (data[i]["sabor"].str() == sabor) {
        soma += data[i]["preco"].number();
        qtd++;
      }
    }
    if (qtd) std::cout << "media " << sabor << ": " << soma / qtd << "\n";
  }
} catch (const riemann::Error &e) {
  std::cerr << "error: " << e.what() << "\n";
  return 1;
}
