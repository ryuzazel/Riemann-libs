/* Riemann client for C: runs the bundled `fetch` binary and returns the decrypted JSON as a string.
 *
 *   char *json = riemann_get("ak_<auth>.<secret>");            // default server: http://localhost:8080
 *   if (!json) { fprintf(stderr, "%s\n", riemann_error()); return 1; }
 *   ...
 *   free(json);
 *
 * Key:    argument, else RIEMANN_KEY.
 * Server: argument, else RIEMANN_SERVER, else http://localhost:8080.
 * Binary: RIEMANN_FETCH, else fetch-<os>-<arch>[.exe] searched next to the executable and the working
 *         directory, in ./bin and walking up the tree (../bin, ../../bin, ...), else `fetch` on PATH.
 *         If the file exists without the executable bit (zip), it is fixed automatically.
 * Not thread safe per watcher: use each riemann_watcher from one thread.
 * riemann_get* return malloc'd memory (release it with free) or NULL on failure.
 */
#ifndef RIEMANN_H
#define RIEMANN_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Full form: key/server may be NULL (-> environment/default); the error message is written to err. */
char *riemann_fetch(const char *key, const char *server, char *err, size_t errlen);

/* Short form, no error buffer. Returns NULL on failure; the message is available from
 * riemann_error() (per thread, valid until the next call).
 *   char *json = riemann_get("ak_...");
 *   char *json = riemann_get_from("ak_...", "https://my-server");                              */
char *riemann_get(const char *key);
char *riemann_get_from(const char *key, const char *server);
const char *riemann_error(void);

/* ===================== Parsed JSON ===================== */
typedef enum { RIEMANN_NULL, RIEMANN_BOOL, RIEMANN_NUMBER, RIEMANN_STRING, RIEMANN_ARRAY, RIEMANN_OBJECT } riemann_type;
typedef struct riemann_json {
  riemann_type type;
  char *key;                 /* member name, when inside an object */
  char *string;              /* RIEMANN_STRING */
  double number;             /* RIEMANN_NUMBER; RIEMANN_BOOL: 0 or 1 */
  struct riemann_json **items; /* array elements / object members */
  size_t len;
} riemann_json;

riemann_json *riemann_json_parse(const char *text);                 /* NULL if not valid JSON */
void riemann_json_free(riemann_json *v);
/* All accessors accept NULL, so calls can be chained without checks. */
const riemann_json *riemann_json_get(const riemann_json *obj, const char *key);
const riemann_json *riemann_json_at(const riemann_json *arr, size_t i);
size_t riemann_json_len(const riemann_json *v);
double riemann_json_number(const riemann_json *v);                  /* 0 if not a number/bool */
const char *riemann_json_string(const riemann_json *v);             /* "" if not a string */
/* A string as is, or a number/bool written as text into buf. */
const char *riemann_json_text(const riemann_json *v, char *buf, size_t n);

/* ===================== Same features as CnR =====================
 * key/server may be NULL (-> RIEMANN_KEY / RIEMANN_SERVER / default).
 * On failure these return NULL and riemann_error() says why.
 * Every riemann_json* returned here must be released with riemann_json_free().        */
riemann_json *riemann_data(const char *key, const char *server);    /* CnR riemann()     */
riemann_json *riemann_last(const char *key, const char *server);    /* CnR riemannLast() */

typedef struct riemann_watcher riemann_watcher;
/* snapshot: 0/1. since: data version to resume after, or -1 for "now". Returns once subscribed. */
riemann_watcher *riemann_watch(const char *key, const char *server, int snapshot, long since);
riemann_watcher *riemann_watch_last(const char *key, const char *server);
/* Next event. timeout_ms < 0 waits forever; on timeout returns {"type":"idle"}. */
riemann_json *riemann_next(riemann_watcher *w, long timeout_ms);
/* Newest record (riemann_watch_last handles only); the same one again if nothing newer in time. */
riemann_json *riemann_latest(riemann_watcher *w, long timeout_ms);
/* Calls on_event for each event until it returns 0 (-> 0). Returns -1 if the subscription stopped.
 * The event is freed after the callback returns. */
typedef int (*riemann_callback)(const riemann_json *event, void *user);
int riemann_listen(riemann_watcher *w, riemann_callback on_event, void *user);
void riemann_close(riemann_watcher *w);                             /* NULL is allowed */

#ifdef __cplusplus
}
#endif
#endif
