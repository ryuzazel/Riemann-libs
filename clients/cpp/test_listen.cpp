// Same as watch_example.cnr. RIEMANN_MAX_EVENTS=N stops after N events. Build (inside cpp/):
//   gcc -c riemann.c -o /tmp/riemann.o && g++ -std=c++17 test_listen.cpp /tmp/riemann.o -o /tmp/t && /tmp/t
#include <cstdlib>
#include <iostream>
#include "riemann.hpp"

static const char *KEY = "ak_XXXX.XXXX";
static const char *SERVER = "http://localhost:8080";

static void print(const char *label, const riemann::Json &r) {
  std::cout << "  " << label << " id=" << r["id"].str() << "  " << r["product"].str() << "  price=" << r["price"].str() << "\n";
}

int main() try {
  const char *max = std::getenv("RIEMANN_MAX_EVENTS");
  int left = max ? std::atoi(max) : 0;

  riemann::Watcher w = riemann::watch(KEY, SERVER);
  std::cout << "subscribed, waiting for changes..." << std::endl;
  w.listen([&](const riemann::Json &ev) {
    if (ev["type"].str() == "change") {
      auto up = ev["upsert"], gone = ev["removed"];
      std::cout << "version " << ev["version"].str() << ": " << up.size() << " new/changed, " << gone.size() << " removed\n";
      for (std::size_t i = 0; i < up.size(); i++) print("NEW/CHANGED ", up[i]);
      for (std::size_t i = 0; i < gone.size(); i++) print("REMOVED     ", gone[i]);
    }
    if (ev["type"].str() == "reset") std::cout << "the data was replaced as a whole: download again if you need it\n";
    std::cout.flush();
    return left == 0 || --left > 0;  // false stops listening
  });
} catch (const riemann::Error &e) {
  std::cerr << "error: " << e.what() << "\n";
  return 1;
}
