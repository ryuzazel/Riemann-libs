#if !defined(_WIN32) && !defined(__APPLE__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE 1 /* readlink, strdup, ... also with -std=c99 */
#endif
#include "riemann.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TIMEOUT_MS 45000
#define DEFAULT_SERVER "http://localhost:8080"

#if defined(_WIN32)
#define OSNAME "windows"
#define EXE ".exe"
#define SEP '\\'
#elif defined(__APPLE__)
#define OSNAME "darwin"
#define EXE ""
#define SEP '/'
#else
#define OSNAME "linux"
#define EXE ""
#define SEP '/'
#endif

#if defined(__aarch64__) || defined(_M_ARM64)
#define ARCH "arm64"
#else
#define ARCH "amd64"
#endif

#define RIEMANN_ERRLEN 512
static void seterr(char *err, size_t n, const char *fmt, const char *a) {
  if (err && n) snprintf(err, n, fmt, a ? a : "");
}

/* growable buffer */
typedef struct { char *p; size_t n, cap; } buf_t;
static int buf_add(buf_t *b, const char *s, size_t k) {
  if (b->n + k + 1 > b->cap) {
    size_t c = b->cap ? b->cap : 4096;
    while (c < b->n + k + 1) c *= 2;
    char *q = (char *)realloc(b->p, c);
    if (!q) return -1;
    b->p = q; b->cap = c;
  }
  memcpy(b->p + b->n, s, k);
  b->n += k; b->p[b->n] = 0;
  return 0;
}

static void trim(char *s) {
  size_t n = strlen(s);
  while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = 0;
}

#ifdef _WIN32
/* ===================== Windows ===================== */
#include <windows.h>

static int is_file(const char *p) {
  DWORD a = GetFileAttributesA(p);
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* RIEMANN_FETCH, or the absolute folders of PATH. Never the current folder: a planted file would get the key. */
static int find_binary(char *out, size_t n) {
  const char *env = getenv("RIEMANN_FETCH");
  if (env && *env) { snprintf(out, n, "%s", env); return 0; }
  const char *path = getenv("PATH");
  const char *names[2] = { "fetch-" OSNAME "-" ARCH EXE, "fetch" EXE };
  for (int k = 0; path && k < 2; k++)
    for (const char *p = path; *p; ) {
      size_t len = strcspn(p, ";");
      if (len > 2 && p[1] == ':' && (p[2] == '\\' || p[2] == '/')) {
        snprintf(out, n, "%.*s\\%s", (int)len, p, names[k]);
        if (is_file(out)) return 0;
      }
      p += len; if (*p) p++;
    }
  return -1;
}

typedef struct { HANDLE h; buf_t b; } reader_t;
static DWORD WINAPI reader(LPVOID arg) {
  reader_t *r = (reader_t *)arg; char tmp[4096]; DWORD got;
  while (ReadFile(r->h, tmp, sizeof tmp, &got, NULL) && got) buf_add(&r->b, tmp, got);
  return 0;
}

static char *fetch_once(const char *key, const char *server, int last, char *err, size_t errlen) {
  if (!key || !*key) key = getenv("RIEMANN_KEY");
  if (!key || !*key) { seterr(err, errlen, "missing API key: pass it as an argument or set RIEMANN_KEY%s", ""); return NULL; }
  if (!server || !*server) server = getenv("RIEMANN_SERVER");
  if (!server || !*server) server = DEFAULT_SERVER;
  char bin[MAX_PATH * 2];
  if (find_binary(bin, sizeof bin)) {
    seterr(err, errlen, "fetch binary not found (set RIEMANN_FETCH or put fetch on PATH)%s", "");
    return NULL;
  }
  SetEnvironmentVariableA("RIEMANN_KEY", key); /* inherited by the child; never passed in argv */
  SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
  HANDLE outR, outW, errR, errW;
  CreatePipe(&outR, &outW, &sa, 0); SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
  CreatePipe(&errR, &errW, &sa, 0); SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOA si; memset(&si, 0, sizeof si); si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = outW; si.hStdError = errW;
  si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  size_t cl = strlen(bin) + strlen(server) + 48;
  char *cmd = (char *)malloc(cl);
  snprintf(cmd, cl, "\"%s\" -server \"%s\"%s", bin, server, last ? " -last" : "");
  PROCESS_INFORMATION pi;
  BOOL ok = CreateProcessA(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
  free(cmd);
  SetEnvironmentVariableA("RIEMANN_KEY", NULL);
  CloseHandle(outW); CloseHandle(errW);
  if (!ok) { CloseHandle(outR); CloseHandle(errR); seterr(err, errlen, "could not run %s", bin); return NULL; }
  reader_t ro = { outR, {0} }, re = { errR, {0} };
  HANDLE th[2] = { CreateThread(NULL, 0, reader, &ro, 0, NULL), CreateThread(NULL, 0, reader, &re, 0, NULL) };
  int timed_out = 0;
  if (WaitForSingleObject(pi.hProcess, TIMEOUT_MS) == WAIT_TIMEOUT) { TerminateProcess(pi.hProcess, 1); timed_out = 1; }
  WaitForMultipleObjects(2, th, TRUE, INFINITE);
  DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(th[0]); CloseHandle(th[1]); CloseHandle(outR); CloseHandle(errR);
  CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
  if (timed_out || code != 0) {
    if (timed_out) seterr(err, errlen, "fetch timed out after 45s%s", "");
    else { if (re.b.p) trim(re.b.p); seterr(err, errlen, "fetch failed: %s", re.b.p && *re.b.p ? re.b.p : "no error message"); }
    free(ro.b.p); free(re.b.p); return NULL;
  }
  free(re.b.p);
  if (!ro.b.p) { ro.b.p = (char *)calloc(1, 1); }
  return ro.b.p;
}


/* ---- watch: child process ---- */
typedef struct { HANDLE proc, in, out, err; } child_t;

static int child_start(child_t *c, const char *key, const char *server, const char *extra) {
  char bin[MAX_PATH * 2], cmd[MAX_PATH * 2 + 2400];
  if (find_binary(bin, sizeof bin)) return -1;
  snprintf(cmd, sizeof cmd, "\"%s\" -watch -server \"%s\" -exit-on-stdin-eof%s", bin, server, extra);
  SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
  HANDLE inR, outW, errW;
  if (!CreatePipe(&inR, &c->in, &sa, 0) || !CreatePipe(&c->out, &outW, &sa, 0) || !CreatePipe(&c->err, &errW, &sa, 0)) return -1;
  SetHandleInformation(c->in, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(c->out, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(c->err, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOA si; memset(&si, 0, sizeof si); si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = errW;
  PROCESS_INFORMATION pi;
  SetEnvironmentVariableA("RIEMANN_KEY", key);
  BOOL ok = CreateProcessA(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
  SetEnvironmentVariableA("RIEMANN_KEY", NULL);
  CloseHandle(inR); CloseHandle(outW); CloseHandle(errW);
  if (!ok) { CloseHandle(c->in); CloseHandle(c->out); CloseHandle(c->err); return -1; }
  CloseHandle(pi.hThread); c->proc = pi.hProcess;
  return 0;
}

static long mono_ms(void) { return (long)GetTickCount64(); }

/* reads what is available on one pipe: 1 got data, 0 nothing, -1 closed */
static int read_some(HANDLE *h, buf_t *b) {
  DWORD avail = 0, got = 0; char tmp[8192];
  if (!*h) return -1;
  if (PeekNamedPipe(*h, NULL, 0, NULL, &avail, NULL)) {
    if (!avail) return 0;
    if (ReadFile(*h, tmp, avail < sizeof tmp ? avail : (DWORD)sizeof tmp, &got, NULL) && got) { buf_add(b, tmp, got); return 1; }
  }
  CloseHandle(*h); *h = NULL; return -1;
}

/* waits up to timeout_ms (<0: forever) for output: 1 progress, 0 timeout, -1 stdout closed */
static int child_pump(child_t *c, buf_t *out, buf_t *errb, long timeout_ms) {
  long end = mono_ms() + timeout_ms;
  for (;;) {
    int e = read_some(&c->err, errb), o = read_some(&c->out, out);
    if (o == 1) return 1;
    if (o == -1) { while (read_some(&c->err, errb) == 1) {} return -1; }
    if (timeout_ms >= 0 && mono_ms() >= end) return 0;
    if (e != 1) Sleep(10);
  }
}

static void child_stop(child_t *c) {
  if (c->in) CloseHandle(c->in); /* -exit-on-stdin-eof: fetch leaves by itself */
  if (WaitForSingleObject(c->proc, 1500) == WAIT_TIMEOUT) { TerminateProcess(c->proc, 1); WaitForSingleObject(c->proc, INFINITE); }
  CloseHandle(c->proc);
  if (c->out) CloseHandle(c->out);
  if (c->err) CloseHandle(c->err);
}
#else
/* ===================== POSIX ===================== */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static int is_exec_file(const char *p) {
  struct stat st;
  return stat(p, &st) == 0 && S_ISREG(st.st_mode) && access(p, X_OK) == 0;
}

/* RIEMANN_FETCH, or the absolute folders of PATH. Never the current folder: a planted file would get the key. */
static int find_binary(char *out, size_t n) {
  const char *env = getenv("RIEMANN_FETCH");
  if (env && *env) { snprintf(out, n, "%s", env); return 0; }
  const char *path = getenv("PATH");
  const char *names[2] = { "fetch-" OSNAME "-" ARCH, "fetch" };
  for (int k = 0; path && k < 2; k++)
    for (const char *p = path; *p; ) {
      size_t len = strcspn(p, ":");
      if (len && *p == '/') { /* relative entries would mean the current folder */
        snprintf(out, n, "%.*s/%s", (int)len, p, names[k]);
        if (is_exec_file(out)) return 0;
      }
      p += len; if (*p) p++;
    }
  return -1;
}

static long now_ms(void) {
  struct timeval tv; gettimeofday(&tv, NULL);
  return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

static char *fetch_once(const char *key, const char *server, int last, char *err, size_t errlen) {
  if (!key || !*key) key = getenv("RIEMANN_KEY");
  if (!key || !*key) { seterr(err, errlen, "missing API key: pass it as an argument or set RIEMANN_KEY%s", ""); return NULL; }
  if (!server || !*server) server = getenv("RIEMANN_SERVER");
  if (!server || !*server) server = DEFAULT_SERVER;
  char bin[8192];
  if (find_binary(bin, sizeof bin)) {
    seterr(err, errlen, "fetch binary not found (set RIEMANN_FETCH or put fetch on PATH)%s", "");
    return NULL;
  }

  /* child environment: ours, with RIEMANN_KEY replaced (the key never goes in argv) */
  size_t ne = 0; while (environ && environ[ne]) ne++;
  char **envp = (char **)calloc(ne + 2, sizeof *envp);
  size_t m = 0;
  for (size_t i = 0; i < ne; i++) if (strncmp(environ[i], "RIEMANN_KEY=", 12) != 0) envp[m++] = environ[i];
  size_t kl = strlen(key) + 13;
  char *kv = (char *)malloc(kl); snprintf(kv, kl, "RIEMANN_KEY=%s", key);
  envp[m++] = kv; envp[m] = NULL;
  char *argv[] = { bin, (char *)"-server", (char *)server, last ? (char *)"-last" : NULL, NULL };

  int po[2], pe[2];
  if (pipe(po) || pipe(pe)) { free(kv); free(envp); seterr(err, errlen, "pipe failed%s", ""); return NULL; }
  pid_t pid = fork();
  if (pid < 0) { free(kv); free(envp); seterr(err, errlen, "fork failed%s", ""); return NULL; }
  if (pid == 0) {
    dup2(po[1], 1); dup2(pe[1], 2);
    close(po[0]); close(po[1]); close(pe[0]); close(pe[1]);
    execve(bin, argv, envp);
    _exit(127);
  }
  free(kv); free(envp);
  close(po[1]); close(pe[1]);

  buf_t out = {0}, er = {0};
  int fo = po[0], fe = pe[0], timed_out = 0;
  long deadline = now_ms() + TIMEOUT_MS;
  char tmp[8192];
  while (fo >= 0 || fe >= 0) {
    struct pollfd fds[2]; int nf = 0, io = -1, ie = -1;
    if (fo >= 0) { fds[nf].fd = fo; fds[nf].events = POLLIN; io = nf++; }
    if (fe >= 0) { fds[nf].fd = fe; fds[nf].events = POLLIN; ie = nf++; }
    long left = deadline - now_ms();
    if (left <= 0) { timed_out = 1; break; }
    int r = poll(fds, nf, (int)left);
    if (r < 0) { if (errno == EINTR) continue; break; }
    if (r == 0) { timed_out = 1; break; }
    if (io >= 0 && (fds[io].revents & (POLLIN | POLLHUP | POLLERR))) {
      ssize_t k = read(fo, tmp, sizeof tmp);
      if (k > 0) buf_add(&out, tmp, (size_t)k); else { close(fo); fo = -1; }
    }
    if (ie >= 0 && (fds[ie].revents & (POLLIN | POLLHUP | POLLERR))) {
      ssize_t k = read(fe, tmp, sizeof tmp);
      if (k > 0) buf_add(&er, tmp, (size_t)k); else { close(fe); fe = -1; }
    }
  }
  if (fo >= 0) close(fo);
  if (fe >= 0) close(fe);
  if (timed_out) kill(pid, SIGKILL);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}

  if (timed_out) { seterr(err, errlen, "fetch timed out after 45s%s", ""); free(out.p); free(er.p); return NULL; }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    if (er.p) trim(er.p);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127 && !(er.p && *er.p))
      seterr(err, errlen, "could not run %s", bin);
    else
      seterr(err, errlen, "fetch failed: %s", er.p && *er.p ? er.p : "no error message");
    free(out.p); free(er.p); return NULL;
  }
  free(er.p);
  if (!out.p) out.p = (char *)calloc(1, 1);
  return out.p;
}

/* ---- watch: child process ---- */
typedef struct { pid_t pid; int in, out, err; } child_t;

static int child_start(child_t *c, const char *key, const char *server, const char *extra) {
  char bin[8192];
  if (find_binary(bin, sizeof bin)) return -1;
  size_t ne = 0; while (environ && environ[ne]) ne++;
  char **envp = (char **)calloc(ne + 2, sizeof *envp);
  size_t m = 0, kl = strlen(key) + 13;
  char *kv = (char *)malloc(kl); snprintf(kv, kl, "RIEMANN_KEY=%s", key);
  for (size_t i = 0; i < ne; i++) if (strncmp(environ[i], "RIEMANN_KEY=", 12) != 0) envp[m++] = environ[i];
  envp[m++] = kv; envp[m] = NULL;

  /* extra is our own flag list, e.g. " -snapshot -since 41" */
  char *flags = strdup(extra), *save = NULL;
  char *argv[16]; int na = 0;
  argv[na++] = bin; argv[na++] = (char *)"-watch"; argv[na++] = (char *)"-server"; argv[na++] = (char *)server;
  argv[na++] = (char *)"-exit-on-stdin-eof";
  for (char *t = strtok_r(flags, " ", &save); t && na < 15; t = strtok_r(NULL, " ", &save)) argv[na++] = t;
  argv[na] = NULL;

  int pi[2], po[2], pe[2], ok = -1;
  if (!pipe(pi) && !pipe(po) && !pipe(pe)) {
    int fds[6] = { pi[0], pi[1], po[0], po[1], pe[0], pe[1] };
    for (int i = 0; i < 6; i++) fcntl(fds[i], F_SETFD, FD_CLOEXEC); /* never leak into another watcher */
    pid_t pid = fork();
    if (pid == 0) { dup2(pi[0], 0); dup2(po[1], 1); dup2(pe[1], 2); execve(bin, argv, envp); _exit(127); }
    close(pi[0]); close(po[1]); close(pe[1]);
    if (pid > 0) { c->pid = pid; c->in = pi[1]; c->out = po[0]; c->err = pe[0]; ok = 0; }
    else { close(pi[1]); close(po[0]); close(pe[0]); }
  }
  free(flags); free(kv); free(envp);
  return ok;
}

static long mono_ms(void) { return now_ms(); }

/* waits up to timeout_ms (<0: forever) for output: 1 progress, 0 timeout, -1 stdout closed */
static int child_pump(child_t *c, buf_t *out, buf_t *errb, long timeout_ms) {
  long end = now_ms() + timeout_ms;
  char tmp[8192];
  for (;;) {
    struct pollfd f[2];
    f[0].fd = c->out; f[0].events = POLLIN; f[0].revents = 0;
    f[1].fd = c->err; f[1].events = POLLIN; f[1].revents = 0; /* poll ignores fd -1 */
    long left = timeout_ms < 0 ? -1 : end - now_ms();
    if (timeout_ms >= 0 && left < 0) left = 0;
    int r = poll(f, 2, (int)left);
    if (r < 0) { if (errno == EINTR) continue; return -1; }
    if (r == 0) return 0;
    if (f[1].revents) {
      ssize_t k = read(c->err, tmp, sizeof tmp);
      if (k > 0) buf_add(errb, tmp, (size_t)k); else { close(c->err); c->err = -1; }
    }
    if (f[0].revents) {
      ssize_t k = read(c->out, tmp, sizeof tmp);
      if (k > 0) { buf_add(out, tmp, (size_t)k); return 1; }
      /* stdout closed: collect the reason before reporting */
      while (c->err >= 0 && (k = read(c->err, tmp, sizeof tmp)) > 0) buf_add(errb, tmp, (size_t)k);
      return -1;
    }
    if (timeout_ms >= 0 && now_ms() >= end) return 0;
  }
}

static void child_stop(child_t *c) {
  close(c->in); /* -exit-on-stdin-eof: fetch leaves by itself */
  int st, done = 0;
  for (int i = 0; i < 75 && !done; i++) {
    pid_t r = waitpid(c->pid, &st, WNOHANG);
    if (r == c->pid || (r < 0 && errno != EINTR)) done = 1; else usleep(20000);
  }
  if (!done) { kill(c->pid, SIGKILL); while (waitpid(c->pid, &st, 0) < 0 && errno == EINTR) {} }
  if (c->out >= 0) close(c->out);
  if (c->err >= 0) close(c->err);
}
#endif

char *riemann_fetch(const char *key, const char *server, char *err, size_t errlen) {
  return fetch_once(key, server, 0, err, errlen);
}

/* ===================== Short API (portable) ===================== */
#if defined(_MSC_VER)
#define RIEMANN_TLS __declspec(thread)
#elif defined(__GNUC__)
#define RIEMANN_TLS __thread
#else
#define RIEMANN_TLS _Thread_local
#endif

static RIEMANN_TLS char g_err[512];

const char *riemann_error(void) { return g_err; }

char *riemann_get_from(const char *key, const char *server) {
  g_err[0] = 0;
  return riemann_fetch(key, server, g_err, sizeof g_err);
}

char *riemann_get(const char *key) { return riemann_get_from(key, NULL); }

/* ===================== JSON ===================== */
typedef struct { const char *p; int depth; } js_t;

static void js_ws(js_t *j) { while (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r') j->p++; }

static int js_hex4(const char *s, unsigned *out) {
  unsigned v = 0;
  for (int i = 0; i < 4; i++) {
    char c = s[i];
    v <<= 4;
    if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
    else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
    else return -1;
  }
  *out = v;
  return 0;
}

static char *js_str(js_t *j) {
  if (*j->p != '"') return NULL;
  j->p++;
  buf_t b = {0};
  if (buf_add(&b, "", 0)) return NULL;
  while (*j->p && *j->p != '"') {
    if (*j->p != '\\') { buf_add(&b, j->p++, 1); continue; }
    char e = j->p[1];
    j->p += 2;
    if (e == 'u') {
      unsigned u, lo;
      if (js_hex4(j->p, &u)) goto bad;
      j->p += 4;
      if (u >= 0xD800 && u < 0xDC00 && j->p[0] == '\\' && j->p[1] == 'u' && !js_hex4(j->p + 2, &lo) && lo >= 0xDC00 && lo < 0xE000) {
        u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
        j->p += 6;
      }
      char t[4]; int n;
      if (u < 0x80) { t[0] = (char)u; n = 1; }
      else if (u < 0x800) { t[0] = (char)(0xC0 | (u >> 6)); t[1] = (char)(0x80 | (u & 63)); n = 2; }
      else if (u < 0x10000) { t[0] = (char)(0xE0 | (u >> 12)); t[1] = (char)(0x80 | ((u >> 6) & 63)); t[2] = (char)(0x80 | (u & 63)); n = 3; }
      else { t[0] = (char)(0xF0 | (u >> 18)); t[1] = (char)(0x80 | ((u >> 12) & 63)); t[2] = (char)(0x80 | ((u >> 6) & 63)); t[3] = (char)(0x80 | (u & 63)); n = 4; }
      buf_add(&b, t, (size_t)n);
    } else {
      char c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
      if (e != 'n' && e != 't' && e != 'r' && e != 'b' && e != 'f' && e != '"' && e != '\\' && e != '/') goto bad;
      buf_add(&b, &c, 1);
    }
  }
  if (*j->p != '"') goto bad;
  j->p++;
  return b.p;
bad:
  free(b.p);
  return NULL;
}

void riemann_json_free(riemann_json *v) {
  if (!v) return;
  for (size_t i = 0; i < v->len; i++) riemann_json_free(v->items[i]);
  free(v->items); free(v->key); free(v->string); free(v);
}

static riemann_json *js_value(js_t *j) {
  js_ws(j);
  riemann_json *v = (riemann_json *)calloc(1, sizeof *v);
  if (!v) return NULL;
  char c = *j->p;
  if (c == '{' || c == '[') {
    char close_ch = c == '{' ? '}' : ']';
    v->type = c == '{' ? RIEMANN_OBJECT : RIEMANN_ARRAY;
    if (++j->depth > 500) goto bad;
    j->p++; js_ws(j);
    size_t cap = 0;
    while (*j->p != close_ch) {
      char *key = NULL;
      if (c == '{') {
        js_ws(j);
        if (!(key = js_str(j))) goto bad;
        js_ws(j);
        if (*j->p++ != ':') { free(key); goto bad; }
      }
      riemann_json *item = js_value(j);
      if (!item) { free(key); goto bad; }
      item->key = key;
      if (v->len == cap) {
        cap = cap ? cap * 2 : 8;
        riemann_json **q = (riemann_json **)realloc(v->items, cap * sizeof *q);
        if (!q) { riemann_json_free(item); goto bad; }
        v->items = q;
      }
      v->items[v->len++] = item;
      js_ws(j);
      if (*j->p == ',') { j->p++; js_ws(j); if (*j->p == close_ch) goto bad; }
      else if (*j->p != close_ch) goto bad;
    }
    j->p++; j->depth--;
  } else if (c == '"') {
    v->type = RIEMANN_STRING;
    if (!(v->string = js_str(j))) goto bad;
  } else if (!strncmp(j->p, "true", 4)) { v->type = RIEMANN_BOOL; v->number = 1; j->p += 4; }
  else if (!strncmp(j->p, "false", 5)) { v->type = RIEMANN_BOOL; j->p += 5; }
  else if (!strncmp(j->p, "null", 4)) { v->type = RIEMANN_NULL; j->p += 4; }
  else if (c == '-' || (c >= '0' && c <= '9')) {
    char *end;
    v->type = RIEMANN_NUMBER;
    v->number = strtod(j->p, &end); /* assumes the "C" numeric locale (the default) */
    j->p = end;
  } else goto bad;
  return v;
bad:
  riemann_json_free(v);
  return NULL;
}

riemann_json *riemann_json_parse(const char *text) {
  js_t j = { text ? text : "", 0 };
  riemann_json *v = js_value(&j);
  if (v) { js_ws(&j); if (*j.p) { riemann_json_free(v); v = NULL; } }
  return v;
}

const riemann_json *riemann_json_get(const riemann_json *o, const char *key) {
  if (o && o->type == RIEMANN_OBJECT)
    for (size_t i = 0; i < o->len; i++) if (!strcmp(o->items[i]->key, key)) return o->items[i];
  return NULL;
}
const riemann_json *riemann_json_at(const riemann_json *a, size_t i) { return a && i < a->len ? a->items[i] : NULL; }
size_t riemann_json_len(const riemann_json *v) { return v ? v->len : 0; }
double riemann_json_number(const riemann_json *v) { return v ? v->number : 0; }
const char *riemann_json_string(const riemann_json *v) { return v && v->type == RIEMANN_STRING ? v->string : ""; }
const char *riemann_json_text(const riemann_json *v, char *buf, size_t n) {
  if (v && v->type == RIEMANN_STRING) return v->string;
  if (v && v->type == RIEMANN_NUMBER) snprintf(buf, n, "%.15g", v->number);
  else if (v && v->type == RIEMANN_BOOL) snprintf(buf, n, "%s", v->number ? "true" : "false");
  else snprintf(buf, n, "%s", "");
  return buf;
}

/* ===================== riemann() / riemannLast() ===================== */
static riemann_json *fetch_parsed(const char *key, const char *server, int last) {
  g_err[0] = 0;
  char *text = fetch_once(key, server, last, g_err, sizeof g_err);
  if (!text) return NULL;
  riemann_json *v = riemann_json_parse(*text ? text : "null");
  free(text);
  if (!v) seterr(g_err, sizeof g_err, "the response is not valid JSON%s", "");
  return v;
}
riemann_json *riemann_data(const char *key, const char *server) { return fetch_parsed(key, server, 0); }
riemann_json *riemann_last(const char *key, const char *server) { return fetch_parsed(key, server, 1); }

/* ===================== watch ===================== */
struct riemann_watcher {
  child_t child;
  buf_t out, err;     /* stdout not yet consumed (starts at `off`); tail of stderr */
  size_t off, scan;   /* scan: how far "ready" has been searched */
  int eof, last_mode;
  char *latest;       /* newest "last" line delivered so far */
};

static int is_type(const char *line, const char *type) {
  char p[32];
  snprintf(p, sizeof p, "{\"type\":\"%s\"", type);
  return !strncmp(line, p, strlen(p));
}

/* one pump step: >0 new data, 0 timeout, -1 the child is gone */
static int w_pump(riemann_watcher *w, long timeout_ms) {
  if (w->eof) return -1;
  if (w->off > 65536 && w->off > w->out.n / 2) { /* drop consumed bytes */
    memmove(w->out.p, w->out.p + w->off, w->out.n - w->off + 1);
    w->out.n -= w->off; w->scan = w->scan > w->off ? w->scan - w->off : 0; w->off = 0;
  }
  int r = child_pump(&w->child, &w->out, &w->err, timeout_ms);
  if (w->err.n > 8192) { memmove(w->err.p, w->err.p + w->err.n - 8192, 8193); w->err.n = 8192; }
  if (r < 0) w->eof = 1;
  return r;
}

/* next complete line already received (malloc'd), or NULL */
static char *w_line(riemann_watcher *w) {
  while (w->off < w->out.n) {
    char *start = w->out.p + w->off, *nl = strchr(start, '\n');
    if (!nl) break;
    size_t n = (size_t)(nl - start);
    w->off += n + 1;
    if (n && start[n - 1] == '\r') n--;
    if (!n) continue;
    char *s = (char *)malloc(n + 1);
    if (s) { memcpy(s, start, n); s[n] = 0; }
    return s;
  }
  return NULL;
}

/* fetch's own "error: ..." line if any, else its stderr */
static void w_stopped(riemann_watcher *w, const char *fmt) {
  char *e = w->err.p, *found = NULL;
  for (char *p = e; p && (p = strstr(p, "error: ")); p += 7) found = p + 7;
  if (found) e = found;
  if (e) trim(e);
  if (found) { char *nl = strchr(e, '\n'); if (nl) *nl = 0; }
  seterr(g_err, sizeof g_err, fmt, e && *e ? e : "the fetch process ended unexpectedly");
}

void riemann_close(riemann_watcher *w) {
  if (!w) return;
  child_stop(&w->child);
  free(w->out.p); free(w->err.p); free(w->latest); free(w);
}

static riemann_watcher *watch_start(const char *key, const char *server, const char *flags, int last_mode) {
  g_err[0] = 0;
  if (!key || !*key) key = getenv("RIEMANN_KEY");
  if (!key || !*key) { seterr(g_err, sizeof g_err, "missing API key: pass it as an argument or set RIEMANN_KEY%s", ""); return NULL; }
  if (!server || !*server) server = getenv("RIEMANN_SERVER");
  if (!server || !*server) server = DEFAULT_SERVER;
  riemann_watcher *w = (riemann_watcher *)calloc(1, sizeof *w);
  if (!w) return NULL;
  w->last_mode = last_mode;
  if (child_start(&w->child, key, server, flags)) {
    seterr(g_err, sizeof g_err, "could not run fetch (set RIEMANN_FETCH or put fetch on PATH)%s", "");
    free(w);
    return NULL;
  }
  /* return only once subscribed: "ready" is left in the queue (after the snapshot, if any) */
  long end = mono_ms() + TIMEOUT_MS;
  for (;;) {
    while (w->scan < w->out.n) {
      char *start = w->out.p + w->scan, *nl = strchr(start, '\n');
      if (!nl) break;
      if (is_type(start, "ready")) return w;
      w->scan = (size_t)(nl - w->out.p) + 1;
    }
    long left = end - mono_ms();
    int r = left > 0 ? w_pump(w, left) : 0;
    if (r <= 0) {
      if (r == 0) seterr(g_err, sizeof g_err, "timed out waiting for the subscription (45 s)%s", "");
      else w_stopped(w, "fetch failed: %s");
      riemann_close(w);
      return NULL;
    }
  }
}

riemann_watcher *riemann_watch(const char *key, const char *server, int snapshot, long since) {
  char flags[64] = "";
  if (snapshot && since >= 0) { seterr(g_err, sizeof g_err, "snapshot and since cannot be used together%s", ""); return NULL; }
  if (snapshot) snprintf(flags, sizeof flags, " -snapshot");
  else if (since >= 0) snprintf(flags, sizeof flags, " -since %ld", since);
  return watch_start(key, server, flags, 0);
}

riemann_watcher *riemann_watch_last(const char *key, const char *server) {
  return watch_start(key, server, " -last", 1);
}

riemann_json *riemann_next(riemann_watcher *w, long timeout_ms) {
  g_err[0] = 0;
  if (!w) { seterr(g_err, sizeof g_err, "invalid watcher%s", ""); return NULL; }
  long end = mono_ms() + timeout_ms;
  char *line;
  while (!(line = w_line(w))) {
    long left = timeout_ms < 0 ? -1 : end - mono_ms();
    if (timeout_ms >= 0 && left < 0) left = 0;
    int r = w_pump(w, left);
    if (r < 0) { if ((line = w_line(w))) break; w_stopped(w, "the watcher stopped: %s"); return NULL; }
    if (r == 0) return riemann_json_parse("{\"type\":\"idle\"}");
  }
  riemann_json *v = riemann_json_parse(line);
  free(line);
  if (!v) seterr(g_err, sizeof g_err, "unreadable event%s", "");
  return v;
}

/* consumes everything already received, keeping the newest "last"; returns 1 if there was one */
static int w_take_last(riemann_watcher *w) {
  int found = 0;
  char *line;
  while ((line = w_line(w))) {
    if (is_type(line, "last")) { free(w->latest); w->latest = line; found = 1; }
    else free(line);
  }
  return found;
}

riemann_json *riemann_latest(riemann_watcher *w, long timeout_ms) {
  g_err[0] = 0;
  if (!w || !w->last_mode) { seterr(g_err, sizeof g_err, "riemann_latest needs a handle from riemann_watch_last%s", ""); return NULL; }
  long end = mono_ms() + timeout_ms;
  /* drain what is already waiting (bounded, so a fast producer cannot hold us here) */
  for (int i = 0; i < 4096 && w_pump(w, 0) > 0; i++) {}
  int found = w_take_last(w);
  while (!found) {
    long left = timeout_ms < 0 ? -1 : end - mono_ms();
    if (timeout_ms >= 0 && left < 0) left = 0;
    int r = w_pump(w, left);
    found = w_take_last(w);
    if (r <= 0) break;
  }
  if (!found && w->eof) { w_stopped(w, "the watcher stopped: %s"); return NULL; }
  if (!w->latest) { seterr(g_err, sizeof g_err, "no data yet%s", ""); return NULL; }
  riemann_json *ev = riemann_json_parse(w->latest), *rec = NULL;
  for (size_t i = 0; ev && i < ev->len; i++)
    if (!strcmp(ev->items[i]->key, "record")) {
      rec = ev->items[i];
      ev->items[i] = ev->items[--ev->len]; /* detach the record from the event */
      break;
    }
  riemann_json_free(ev);
  if (!rec) seterr(g_err, sizeof g_err, "event without a record%s", "");
  return rec;
}

int riemann_listen(riemann_watcher *w, riemann_callback on_event, void *user) {
  for (;;) {
    riemann_json *ev = riemann_next(w, -1);
    if (!ev) return -1;
    int keep = on_event(ev, user);
    riemann_json_free(ev);
    if (!keep) return 0;
  }
}
