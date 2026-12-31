/* Offline test of every function, against tools/fake-fetch.py (see ../run-offline-tests.sh). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "riemann.h"

#define K "ak_test.ok"
#define TYPE(e) riemann_json_string(riemann_json_get(e, "type"))
#define NUM(e, k) riemann_json_number(riemann_json_get(e, k))

static void expect(riemann_watcher *w, const char *type) {
  riemann_json *e = riemann_next(w, 5000);
  assert(e && !strcmp(TYPE(e), type));
  riemann_json_free(e);
}
static int count(const riemann_json *e, void *user) { (void)e; return ++*(int *)user < 2; }

int main(void) {
  riemann_json *d = riemann_data(K, "s");
  assert(d && riemann_json_len(d) == 2);
  assert(!strcmp(riemann_json_string(riemann_json_get(riemann_json_at(d, 1), "product")), "Caf\xc3\xa9 \"A\"\n\xe2\x98\x95"));
  riemann_json_free(d);
  char *raw = riemann_get_from(K, "s");
  assert(raw && raw[0] == '['); free(raw);
  d = riemann_last(K, "s");
  assert(d && NUM(d, "id") == 2); riemann_json_free(d);

  riemann_watcher *w = riemann_watch(K, "s", 1, -1);
  assert(w);
  expect(w, "snapshot"); expect(w, "ready"); expect(w, "change"); expect(w, "reset"); expect(w, "idle");
  riemann_close(w);

  w = riemann_watch(K, "s", 0, 41);
  assert(w);
  riemann_json *e = riemann_next(w, 5000);
  assert(NUM(e, "version") == 41); riemann_json_free(e);
  int n = 0;
  assert(riemann_listen(w, count, &n) == 0 && n == 2);
  riemann_close(w);

  w = riemann_watch_last(K, "s");
  assert(w);
  for (int i = 0; i < 2; i++) { /* newest only; then the same one again on timeout */
    riemann_json *r = riemann_latest(w, 200);
    assert(r && NUM(r, "id") == 3); riemann_json_free(r);
  }
  riemann_close(w);

  assert(!riemann_watch("ak_bad.x", "s", 0, -1) && strstr(riemann_error(), "key revoked"));
  assert(!riemann_data("ak_bad.x", "s") && strstr(riemann_error(), "key revoked"));
  assert(!riemann_watch(K, "s", 1, 3));

  w = riemann_watch("ak_die.x", "s", 0, -1);
  assert(w);
  expect(w, "ready");
  assert(!riemann_next(w, 5000) && strstr(riemann_error(), "key revoked"));
  riemann_close(w);
  puts("C: OK");
  return 0;
}
