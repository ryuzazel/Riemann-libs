package riemann

// Offline tests for Watch: a fake `fetch` (a shell script) stands in for the real binary.
// Run (inside go/):  go test -run 'Watch' -v        TestWatchLive only runs with RIEMANN_KEY + RIEMANN_SERVER set.

import (
	"context"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"
)

const fakeFetch = `#!/bin/sh
mode="${FAKE_MODE:-ok}"
printf '{"args":"%s","has_key":"%s"}' "$*" "${RIEMANN_KEY:+yes}" > "$FAKE_LOG"
if [ "$mode" = fail ]; then
  printf 'key fingerprint: abcd\nerror: HTTP 403: key revoked\n' >&2; exit 1
fi
if [ "$mode" = silent ]; then cat >/dev/null; exit 0; fi
case "$*" in *-snapshot*) printf '{"type":"snapshot","version":5,"data":[{"id":1}]}\n';; esac
printf '{"type":"ready","version":5}\n'
if [ "$mode" = die_later ]; then
  printf '{"type":"change","version":6,"upsert":[{"id":2}]}\n'
  printf 'error: HTTP 403: key revoked\n' >&2; exit 1
fi
printf '{"type":"change","version":6,"upsert":[{"id":2,"name":"novo"}],"removed":[{"id":1}]}\n'
cat >/dev/null   # stays alive until the parent closes our stdin (-exit-on-stdin-eof)
echo 1 > "$FAKE_LOG.exited"
`

func setupFake(t *testing.T, mode string) (logPath string) {
	t.Helper()
	if runtime.GOOS == "windows" {
		t.Skip("fake fetch is a shell script")
	}
	dir := t.TempDir()
	bin := filepath.Join(dir, "fake-fetch")
	if err := os.WriteFile(bin, []byte(fakeFetch), 0o755); err != nil {
		t.Fatal(err)
	}
	logPath = filepath.Join(dir, "log.json")
	t.Setenv("RIEMANN_FETCH", bin)
	t.Setenv("FAKE_LOG", logPath)
	t.Setenv("FAKE_MODE", mode)
	return logPath
}

func next(t *testing.T, w *Watcher) Event {
	t.Helper()
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	ev, err := w.Next(ctx)
	if err != nil {
		t.Fatal(err)
	}
	return ev
}

func TestWatchEventsInOrderAndKeyNotInArgv(t *testing.T) {
	log := setupFake(t, "ok")
	w, err := Watch("ak_a.b", WithServer("http://srv"))
	if err != nil {
		t.Fatal(err)
	}
	defer w.Close()
	if ev := next(t, w); ev.Type != "ready" || ev.Version != 5 {
		t.Fatalf("ready: %+v", ev)
	}
	ev := next(t, w)
	if ev.Type != "change" || string(ev.Upsert[0]) != `{"id":2,"name":"novo"}` || string(ev.Removed[0]) != `{"id":1}` {
		t.Fatalf("change: %+v", ev)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 200*time.Millisecond)
	defer cancel()
	if _, err := w.Next(ctx); !errors.Is(err, context.DeadlineExceeded) {
		t.Fatalf("nothing new: want a deadline error, got %v", err)
	}
	raw, _ := os.ReadFile(log)
	var a struct{ Args, Has_key string }
	json.Unmarshal(raw, &a)
	if !strings.HasPrefix(a.Args, "-watch -server http://srv -exit-on-stdin-eof") || a.Has_key != "yes" || strings.Contains(a.Args, "ak_a.b") {
		t.Fatalf("args/env: %s", raw)
	}
}

func TestWatchSnapshotComesBeforeReadyAndIsNotLost(t *testing.T) {
	setupFake(t, "ok")
	w, err := Watch("ak_a.b", WithSnapshot())
	if err != nil {
		t.Fatal(err)
	}
	defer w.Close()
	var types []string
	for i := 0; i < 3; i++ {
		types = append(types, next(t, w).Type)
	}
	if strings.Join(types, ",") != "snapshot,ready,change" {
		t.Fatalf("order: %v", types)
	}
}

func TestWatchSinceIsPassed(t *testing.T) {
	log := setupFake(t, "ok")
	w, err := Watch("ak_a.b", WithSince(41))
	if err != nil {
		t.Fatal(err)
	}
	w.Close()
	raw, _ := os.ReadFile(log)
	if !strings.Contains(string(raw), "-since 41") {
		t.Fatalf("args: %s", raw)
	}
}

func TestWatchCloseStopsTheChildAndIsIdempotent(t *testing.T) {
	log := setupFake(t, "ok")
	w, err := Watch("ak_a.b")
	if err != nil {
		t.Fatal(err)
	}
	w.Close()
	w.Close()
	if _, err := os.Stat(log + ".exited"); err != nil {
		t.Fatal("the child did not exit by itself when stdin was closed")
	}
	ctx, cancel := context.WithTimeout(context.Background(), time.Second)
	defer cancel()
	for { // drain what was already read, then ErrClosed
		if _, err := w.Next(ctx); err != nil {
			if !errors.Is(err, ErrClosed) {
				t.Fatalf("after Close want ErrClosed, got %v", err)
			}
			break
		}
	}
}

func TestWatchStartupFailureHasTheRealMessage(t *testing.T) {
	setupFake(t, "fail")
	_, err := Watch("ak_a.b")
	if err == nil || !strings.Contains(err.Error(), "HTTP 403: key revoked") || strings.Contains(err.Error(), "fingerprint") {
		t.Fatalf("got %v", err)
	}
}

func TestWatchStartupTimeout(t *testing.T) {
	setupFake(t, "silent")
	old := Timeout
	Timeout = 500 * time.Millisecond
	defer func() { Timeout = old }()
	start := time.Now()
	_, err := Watch("ak_a.b")
	if err == nil || !strings.Contains(err.Error(), "timed out") || time.Since(start) > 5*time.Second {
		t.Fatalf("got %v after %v", err, time.Since(start))
	}
}

func TestWatchThatDiesLaterReturnsAnError(t *testing.T) {
	setupFake(t, "die_later")
	w, err := Watch("ak_a.b")
	if err != nil {
		t.Fatal(err)
	}
	defer w.Close()
	next(t, w) // ready
	next(t, w) // change
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	if _, err := w.Next(ctx); err == nil || !strings.Contains(err.Error(), "key revoked") {
		t.Fatalf("got %v", err)
	}
}

func TestWatchLastIsPassedAndRefusesConflicts(t *testing.T) {
	log := setupFake(t, "ok")
	w, err := Watch("ak_a.b", WithLast())
	if err != nil {
		t.Fatal(err)
	}
	w.Close()
	if raw, _ := os.ReadFile(log); !strings.Contains(string(raw), "-last") {
		t.Fatalf("args: %s", raw)
	}
	if _, err := Watch("ak_a.b", WithLast(), WithSnapshot()); err == nil {
		t.Fatal("WithLast + WithSnapshot must be refused")
	}
	if _, err := Watch("ak_a.b", WithLast(), WithSince(3)); err == nil {
		t.Fatal("WithLast + WithSince must be refused")
	}
}

func TestWatchArgumentErrors(t *testing.T) {
	t.Setenv("RIEMANN_KEY", "")
	if _, err := Watch(""); err == nil || !strings.Contains(err.Error(), "missing API key") {
		t.Fatalf("got %v", err)
	}
	if _, err := Watch("ak_a.b", WithSnapshot(), WithSince(3)); err == nil {
		t.Fatal("WithSnapshot + WithSince must be refused")
	}
}

// Against a real server: RIEMANN_KEY, RIEMANN_SERVER (and RIEMANN_FETCH) set. Prints events until one "change".
func TestWatchLive(t *testing.T) {
	if os.Getenv("RIEMANN_KEY") == "" || os.Getenv("RIEMANN_SERVER") == "" || os.Getenv("RIEMANN_LIVE") == "" {
		t.Skip("set RIEMANN_KEY, RIEMANN_SERVER and RIEMANN_LIVE=1 to run against a real server")
	}
	w, err := Watch("")
	if err != nil {
		t.Fatal(err)
	}
	defer w.Close()
	if f := os.Getenv("RIEMANN_LIVE_READY"); f != "" {
		os.WriteFile(f, []byte("1"), 0o644)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 20*time.Second)
	defer cancel()
	for {
		ev, err := w.Next(ctx)
		if err != nil {
			t.Fatal(err)
		}
		out, _ := json.Marshal(ev)
		println(string(out))
		if ev.Type == "change" {
			return
		}
	}
}
