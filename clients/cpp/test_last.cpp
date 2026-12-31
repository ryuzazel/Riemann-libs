// Same as last_example.cnr: only the newest record. Build (inside cpp/):
//   gcc -c riemann.c -o /tmp/riemann.o && g++ -std=c++17 test_last.cpp /tmp/riemann.o -o /tmp/t && /tmp/t
#include <iostream>
#include "riemann.hpp"

static const char *KEY = "ak_XXXX.XXXX";
static const char *SERVER = "http://localhost:8080";

int main() try {
  riemann::Json now = riemann::last(KEY, SERVER);
  std::cout << "newest right now: id=" << now["id"].str() << "  " << now["product"].str()
            << "  price=" << now["price"].str() << "\n";
} catch (const riemann::Error &e) {
  std::cerr << "error: " << e.what() << "\n";
  return 1;
}
