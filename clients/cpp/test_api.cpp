// Offline test of every function, against tools/fake-fetch.py (see ../run-offline-tests.sh).
#include <cassert>
#include <iostream>
#include "riemann.hpp"

int main() {
  const std::string K = "ak_test.ok";
  assert(riemann::data(K, "s").size() == 2);
  assert(riemann::fetch(K, "s")[0] == '[');
  assert(riemann::last(K, "s")["id"].number() == 2);
  auto w = riemann::watch(K, "s", true);
  for (const char *t : {"snapshot", "ready", "change", "reset", "idle"}) assert(w.next(t == std::string("idle") ? 100 : 5000)["type"].str() == t);
  w.close();
  assert(riemann::watch(K, "s", false, 41).next(5000)["version"].number() == 41);
  auto l = riemann::watch_last(K, "s");
  assert(l.latest(200)["id"].number() == 3);
  assert(l.latest(200)["id"].number() == 3);
  int n = 0;
  riemann::watch(K, "s").listen([&](const riemann::Json &) { return ++n < 2; });
  assert(n == 2);
  try { riemann::watch("ak_bad.x", "s"); assert(false); }
  catch (const riemann::Error &e) { assert(std::string(e.what()).find("key revoked") != std::string::npos); }
  std::cout << "C++: OK\n";
}
