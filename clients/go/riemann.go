// Package riemann runs the bundled `fetch` binary and returns the decrypted JSON as a string.
//
//	json, err := riemann.Fetch("ak_<auth>.<secret>")                  // default server
//	json, err := riemann.Fetch("ak_...", "https://my-server")          // explicit server
//	json, err := riemann.Fetch("")                                     // key from RIEMANN_KEY
//
// No cryptography is implemented here: decryption happens inside the `fetch` binary.
//
// Real time: receive only what changes, instead of downloading everything again.
//
//	w, err := riemann.Watch("")                       // subscribed; only what is NEW from now on
//	defer w.Close()
//	for {
//		ev, err := w.Next(context.Background())       // use a context with a deadline for a timeout
//		if err != nil { break }                       // the subscription stopped (e.g. key revoked)
//		if ev.Type == "change" { fmt.Println(ev.Upsert, ev.Removed) }
//	}
//
//	riemann.Watch(key, riemann.WithServer(url), riemann.WithSnapshot())  // full current data first
//	riemann.Watch(key, riemann.WithSince(41))                            // resume after version 41
package riemann

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"time"
)

// DefaultServer is used when neither the argument nor RIEMANN_SERVER is set.
const DefaultServer = "http://localhost:8080"

// Timeout is the maximum duration of one call to fetch.
var Timeout = 45 * time.Second

// findBinary: RIEMANN_FETCH, or the absolute folders of PATH. Never the current folder: a planted file would get the key.
func findBinary() (string, error) {
	if p := os.Getenv("RIEMANN_FETCH"); p != "" {
		return p, nil
	}
	ext := ""
	if runtime.GOOS == "windows" {
		ext = ".exe"
	}
	for _, name := range []string{"fetch-" + runtime.GOOS + "-" + runtime.GOARCH + ext, "fetch" + ext} {
		for _, d := range filepath.SplitList(os.Getenv("PATH")) {
			p := filepath.Join(d, name)
			if st, err := os.Stat(p); filepath.IsAbs(d) && err == nil && !st.IsDir() && (ext != "" || st.Mode()&0o111 != 0) {
				return p, nil
			}
		}
	}
	return "", errors.New("fetch not found (set RIEMANN_FETCH or put fetch on PATH)")
}

// Fetch returns the decrypted JSON.
//
// An empty key falls back to RIEMANN_KEY. The optional server falls back to
// RIEMANN_SERVER, then to http://localhost:8080. The key never appears in errors.
func Fetch(key string, servers ...string) (string, error) {
	return fetchOnce(key, nil, servers...)
}

// Data is CnR's riemann(): the parsed JSON (Fetch is riemannRaw()).
func Data(key string, servers ...string) (any, error) {
	return parsed(fetchOnce(key, nil, servers...))
}

// Last is CnR's riemannLast(): only the newest record, once. The list is not downloaded.
func Last(key string, servers ...string) (any, error) {
	return parsed(fetchOnce(key, []string{"-last"}, servers...))
}

func parsed(text string, err error) (any, error) {
	if err != nil || strings.TrimSpace(text) == "" {
		return nil, err
	}
	var v any
	if err := json.Unmarshal([]byte(text), &v); err != nil {
		return nil, fmt.Errorf("the response is not valid JSON: %v", err)
	}
	return v, nil
}

func fetchOnce(key string, extra []string, servers ...string) (string, error) {
	server := ""
	if len(servers) > 0 {
		server = servers[0]
	}
	if key == "" {
		key = os.Getenv("RIEMANN_KEY")
	}
	if key == "" {
		return "", errors.New("missing API key: pass it as an argument or set RIEMANN_KEY")
	}
	if server == "" {
		server = os.Getenv("RIEMANN_SERVER")
	}
	if server == "" {
		server = DefaultServer
	}
	bin, err := findBinary()
	if err != nil {
		return "", err
	}
	ctx, cancel := context.WithTimeout(context.Background(), Timeout)
	defer cancel()
	cmd := exec.CommandContext(ctx, bin, append([]string{"-server", server}, extra...)...)
	cmd.Env = append(os.Environ(), "RIEMANN_KEY="+key) // key goes through the child's environment, never argv
	var out, stderr bytes.Buffer
	cmd.Stdout, cmd.Stderr = &out, &stderr
	if err := cmd.Run(); err != nil {
		if ctx.Err() == context.DeadlineExceeded {
			return "", fmt.Errorf("fetch timed out after %v", Timeout)
		}
		msg := strings.TrimSpace(stderr.String())
		if msg == "" {
			msg = err.Error()
		}
		return "", fmt.Errorf("fetch failed: %s", msg)
	}
	return out.String(), nil
}
