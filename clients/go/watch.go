package riemann

import (
	"bufio"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"strconv"
	"strings"
	"sync"
	"time"
)

// Event is one thing that happened to the data. Type is one of:
//
//	"ready"    subscribed; changes from now on will arrive
//	"snapshot" the full current data (Data); with WithSnapshot, sent first
//	"change"   Upsert: new or changed records (complete). Removed: records that left.
//	           RemovedUnknown counts removed records this process never saw (so it cannot show them)
//	"last"     with WithLast: the newest record (Record), now and each time it changes
//	"reset"    the data was replaced as a whole: download again if you need the full state
//
// Keep the Version of the last event you handled and pass it to WithSince after a restart.
type Event struct {
	Type           string            `json:"type"`
	Version        int               `json:"version"`
	Data           json.RawMessage   `json:"data,omitempty"`
	Record         json.RawMessage   `json:"record,omitempty"` // "last": the newest record
	Upsert         []json.RawMessage `json:"upsert,omitempty"`
	Removed        []json.RawMessage `json:"removed,omitempty"`
	RemovedUnknown int               `json:"removed_unknown,omitempty"`
}

// ErrClosed is returned by Next after Close.
var ErrClosed = errors.New("riemann: watcher closed")

type watchConfig struct {
	server   string
	snapshot bool
	since    *int
	last     bool
}

// WatchOption configures Watch.
type WatchOption func(*watchConfig)

// WithServer sets the server URL (default: RIEMANN_SERVER, then DefaultServer).
func WithServer(url string) WatchOption { return func(c *watchConfig) { c.server = url } }

// WithSnapshot sends the full current data first (event "snapshot"), then the changes.
func WithSnapshot() WatchOption { return func(c *watchConfig) { c.snapshot = true } }

// WithLast delivers only the NEWEST record (the last one in the list) without downloading the list: events of
// Type "last" with the record in Record, one now and another each time it changes. Not with WithSnapshot/WithSince.
func WithLast() WatchOption { return func(c *watchConfig) { c.last = true } }

// WithSince resumes after this data version instead of "now" (not together with WithSnapshot).
func WithSince(version int) WatchOption { return func(c *watchConfig) { c.since = &version } }

// Watcher is a live subscription. Always Close it: that stops the fetch child process.
type Watcher struct {
	cmd   *exec.Cmd
	stdin io.WriteCloser
	lines chan []byte   // closed when the child's stdout ends
	pre   [][]byte      // lines read before "ready" (the snapshot), delivered first
	quit  chan struct{} // closed by Close, so a reader blocked on a full channel can leave

	lastMode bool
	latest   json.RawMessage

	mu     sync.Mutex
	stderr []string
	closed bool
	done   chan struct{} // closed when the child has been reaped
	werr   error
}

// Watch subscribes to changes and returns once subscribed (the first event is "ready", after the
// snapshot if requested). An empty key falls back to RIEMANN_KEY. The key never appears in errors.
func Watch(key string, opts ...WatchOption) (*Watcher, error) {
	var cfg watchConfig
	for _, o := range opts {
		o(&cfg)
	}
	if cfg.snapshot && cfg.since != nil {
		return nil, errors.New("WithSnapshot and WithSince cannot be used together")
	}
	if cfg.last && (cfg.snapshot || cfg.since != nil) {
		return nil, errors.New("WithLast cannot be combined with WithSnapshot or WithSince")
	}
	if key == "" {
		key = os.Getenv("RIEMANN_KEY")
	}
	if key == "" {
		return nil, errors.New("missing API key: pass it as an argument or set RIEMANN_KEY")
	}
	if cfg.server == "" {
		cfg.server = os.Getenv("RIEMANN_SERVER")
	}
	if cfg.server == "" {
		cfg.server = DefaultServer
	}
	bin, err := findBinary()
	if err != nil {
		return nil, err
	}
	args := []string{"-watch", "-server", cfg.server, "-exit-on-stdin-eof"}
	if cfg.snapshot {
		args = append(args, "-snapshot")
	}
	if cfg.since != nil {
		args = append(args, "-since", strconv.Itoa(*cfg.since))
	}
	if cfg.last {
		args = append(args, "-last")
	}
	cmd := exec.Command(bin, args...)
	cmd.Env = append(os.Environ(), "RIEMANN_KEY="+key) // key goes through the child's environment, never argv
	stdin, err := cmd.StdinPipe()
	if err != nil {
		return nil, err
	}
	stdout, err := cmd.StdoutPipe()
	if err != nil {
		return nil, err
	}
	stderr, err := cmd.StderrPipe()
	if err != nil {
		return nil, err
	}
	if err := cmd.Start(); err != nil {
		return nil, fmt.Errorf("could not run fetch: %v", err)
	}
	w := &Watcher{cmd: cmd, stdin: stdin, lines: make(chan []byte, 256), done: make(chan struct{}), quit: make(chan struct{}), lastMode: cfg.last}
	var rd sync.WaitGroup
	rd.Add(2)
	errDone := make(chan struct{})
	go func() { // a full channel makes us stop reading, the pipe fills and fetch waits: no event is ever lost
		defer rd.Done()
		defer close(w.lines)
		defer func() { <-errDone }() // have the reason (stderr) before reporting the end
		r := bufio.NewReaderSize(stdout, 1<<20)
		for {
			line, err := r.ReadBytes('\n')
			if l := strings.TrimSpace(string(line)); l != "" {
				select {
				case w.lines <- []byte(l):
				case <-w.quit:
					return
				}
			}
			if err != nil {
				return
			}
		}
	}()
	go func() {
		defer rd.Done()
		defer close(errDone)
		sc := bufio.NewScanner(stderr)
		for sc.Scan() {
			w.mu.Lock()
			if w.stderr = append(w.stderr, sc.Text()); len(w.stderr) > 40 {
				w.stderr = w.stderr[1:]
			}
			w.mu.Unlock()
		}
	}()
	go func() { rd.Wait(); w.werr = cmd.Wait(); close(w.done) }()

	ctx, cancel := context.WithTimeout(context.Background(), Timeout)
	defer cancel()
	for {
		select {
		case line, ok := <-w.lines:
			if !ok {
				_ = w.Close()
				return nil, fmt.Errorf("fetch failed: %s", w.lastError())
			}
			w.pre = append(w.pre, line)
			if strings.HasPrefix(string(line), `{"type":"ready"`) {
				return w, nil
			}
		case <-ctx.Done():
			_ = w.Close()
			return nil, fmt.Errorf("timed out after %v waiting for the subscription", Timeout)
		}
	}
}

func (w *Watcher) lastError() string {
	w.mu.Lock()
	defer w.mu.Unlock()
	var keep []string
	for _, l := range w.stderr {
		if l == "" || strings.HasPrefix(l, "key fingerprint:") || strings.HasPrefix(l, "waiting for") {
			continue
		}
		keep = append(keep, l)
	}
	for i := len(keep) - 1; i >= 0; i-- {
		if strings.HasPrefix(keep[i], "error: ") {
			return strings.TrimPrefix(keep[i], "error: ")
		}
	}
	if len(keep) == 0 {
		return "the fetch process ended unexpectedly"
	}
	return strings.Join(keep, " | ")
}

// Next returns the next event, waiting until ctx is done (then it returns ctx.Err(), so a context with
// a deadline is the timeout). It returns ErrClosed after Close, and an error describing why if the
// subscription stopped on its own (for example the key was revoked).
func (w *Watcher) Next(ctx context.Context) (Event, error) {
	var raw []byte
	if len(w.pre) > 0 {
		raw, w.pre = w.pre[0], w.pre[1:]
	} else {
		select {
		case l, ok := <-w.lines:
			if !ok {
				w.mu.Lock()
				closed := w.closed
				w.mu.Unlock()
				if closed {
					return Event{}, ErrClosed
				}
				return Event{}, fmt.Errorf("the watcher stopped: %s", w.lastError())
			}
			raw = l
		case <-ctx.Done():
			return Event{}, ctx.Err()
		}
	}
	var ev Event
	if err := json.Unmarshal(raw, &ev); err != nil {
		return Event{}, fmt.Errorf("unreadable event: %v", err)
	}
	return ev, nil
}

// Close stops watching and the fetch child process. Safe to call more than once.
func (w *Watcher) Close() error {
	w.mu.Lock()
	first := !w.closed
	w.closed = true
	w.mu.Unlock()
	if first {
		close(w.quit)
		_ = w.stdin.Close() // -exit-on-stdin-eof: fetch leaves by itself
	}
	select {
	case <-w.done:
	case <-time.After(2 * time.Second):
		_ = w.cmd.Process.Kill()
		<-w.done
	}
	return nil
}

// WatchLast is CnR's riemannWatchLast(): read it with Latest.
func WatchLast(key string, opts ...WatchOption) (*Watcher, error) {
	return Watch(key, append(opts, WithLast())...)
}

// Latest returns the newest record (WatchLast only). It waits for a newer one and returns the most recent;
// if ctx expires first it returns the same record again.
func (w *Watcher) Latest(ctx context.Context) (json.RawMessage, error) {
	if !w.lastMode {
		return nil, errors.New("Latest needs a handle from WatchLast")
	}
	var found json.RawMessage
	var failure error
	expired, cancel := context.WithCancel(context.Background())
	cancel()
	for i := 0; i < 4096; i++ { // drain what is waiting; block only while there is nothing newer
		var ev Event
		var err error
		if len(w.pre) > 0 || len(w.lines) > 0 {
			ev, err = w.Next(context.Background())
		} else if found != nil {
			ev, err = w.Next(expired)
		} else {
			ev, err = w.Next(ctx)
		}
		if err != nil {
			if !errors.Is(err, context.Canceled) && !errors.Is(err, context.DeadlineExceeded) {
				failure = err
			}
			break
		}
		if ev.Type == "last" {
			found = ev.Record
		}
	}
	if found != nil {
		w.latest = found
	} else if failure != nil {
		return nil, failure
	}
	if w.latest == nil {
		return nil, errors.New("no data yet")
	}
	return w.latest, nil
}

// Listen calls onEvent for every event until it returns false (nil), ctx is done, or the subscription stops.
func (w *Watcher) Listen(ctx context.Context, onEvent func(Event) bool) error {
	for {
		ev, err := w.Next(ctx)
		if err != nil {
			return err
		}
		if !onEvent(ev) {
			return nil
		}
	}
}
