/* Same as watch_example.cnr: listens in real time.  gcc -o /tmp/t test_listen.c riemann.c && /tmp/t
 * Set RIEMANN_MAX_EVENTS=N to stop after N events (default: listen forever). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "riemann.h"

#define KEY    "ak_XXXX.XXXX"
#define SERVER "http://localhost:8080"

static void print_record(const char *label, const riemann_json *r) {
  char a[64], b[64], c[64];
  printf("  %s id=%s  %s  price=%s\n", label,
         riemann_json_text(riemann_json_get(r, "id"), a, sizeof a),
         riemann_json_text(riemann_json_get(r, "product"), b, sizeof b),
         riemann_json_text(riemann_json_get(r, "price"), c, sizeof c));
}

static int on_event(const riemann_json *ev, void *user) {
  int *left = (int *)user;
  const char *type = riemann_json_string(riemann_json_get(ev, "type"));
  if (!strcmp(type, "change")) {
    const riemann_json *up = riemann_json_get(ev, "upsert"), *gone = riemann_json_get(ev, "removed");
    printf("version %g: %zu new/changed, %zu removed\n", riemann_json_number(riemann_json_get(ev, "version")),
           riemann_json_len(up), riemann_json_len(gone));
    for (size_t i = 0; i < riemann_json_len(up); i++) print_record("NEW/CHANGED ", riemann_json_at(up, i));
    for (size_t i = 0; i < riemann_json_len(gone); i++) print_record("REMOVED     ", riemann_json_at(gone, i));
  }
  if (!strcmp(type, "reset")) puts("the data was replaced as a whole: download again if you need it");
  fflush(stdout);
  return *left == 0 || --*left > 0; /* 0 stops listening */
}

int main(void) {
  const char *max = getenv("RIEMANN_MAX_EVENTS");
  int left = max ? atoi(max) : 0;
  riemann_watcher *w = riemann_watch(KEY, SERVER, 0, -1);
  if (!w) { fprintf(stderr, "error: %s\n", riemann_error()); return 1; }
  puts("subscribed, waiting for changes...");
  int rc = riemann_listen(w, on_event, &left);
  if (rc) fprintf(stderr, "error: %s\n", riemann_error());
  riemann_close(w);
  return rc ? 1 : 0;
}
