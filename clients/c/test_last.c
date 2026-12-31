/* Same as last_example.cnr: only the newest record.  gcc -o /tmp/t test_last.c riemann.c && /tmp/t */
#include <stdio.h>
#include "riemann.h"

#define KEY    "ak_XXXX.XXXX"
#define SERVER "http://localhost:8080"

int main(void) {
  riemann_json *now = riemann_last(KEY, SERVER);
  if (!now) { fprintf(stderr, "error: %s\n", riemann_error()); return 1; }
  char a[64], b[64], c[64];
  printf("newest right now: id=%s  %s  price=%s\n",
         riemann_json_text(riemann_json_get(now, "id"), a, sizeof a),
         riemann_json_text(riemann_json_get(now, "product"), b, sizeof b),
         riemann_json_text(riemann_json_get(now, "price"), c, sizeof c));
  riemann_json_free(now);
  return 0;
}
