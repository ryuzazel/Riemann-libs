#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "riemann.h"

static const char *KEY = "ak_XXXX.XXXX";
static const char *SERVER = "http://localhost:8080";

int main(void) {
  setenv("RIEMANN_FETCH", "../bin/fetch-linux-amd64", 0);

  riemann_json *data = riemann_data(KEY, SERVER);
  if (!data) {
    fprintf(stderr, "error: %s\n", riemann_error());
    return 1;
  }

  size_t n = riemann_json_len(data);
  printf("rows: %zu\n", n);

  const char *sabores[] = {"Pepperoni", "Margherita", "Mussarela"};
  for (int s = 0; s < 3; s++) {
    double soma = 0;
    int qtd = 0;
    for (size_t i = 0; i < n; i++) {
      const riemann_json *r = riemann_json_at(data, i);
      if (strcmp(riemann_json_string(riemann_json_get(r, "sabor")), sabores[s]) == 0) {
        soma += riemann_json_number(riemann_json_get(r, "preco"));
        qtd++;
      }
    }
    if (qtd) printf("media %s: %.2f\n", sabores[s], soma / qtd);
  }

  riemann_json_free(data);
  return 0;
}
