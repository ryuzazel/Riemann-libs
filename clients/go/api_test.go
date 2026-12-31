package riemann

// Offline test of every function, against tools/fake-fetch.py.   go test -v -run TestAPI

import (
	"context"
	"encoding/json"
	"strings"
	"testing"
	"time"
)

func TestAPI(t *testing.T) {
	t.Setenv("RIEMANN_FETCH", fakeFetchPath())
	const k = "ak_test.ok"
	check := func(ok bool) {
		t.Helper()
		if !ok {
			t.Fatal("check failed")
		}
	}
	within := func(d time.Duration) context.Context {
		ctx, cancel := context.WithTimeout(context.Background(), d)
		t.Cleanup(cancel)
		return ctx
	}
	d, err := Data(k, "s")
	check(err == nil && len(d.([]any)) == 2)
	l, err := Last(k, "s")
	check(err == nil && l.(map[string]any)["id"] == float64(2))

	w, err := Watch(k, WithServer("s"), WithSnapshot())
	check(err == nil)
	for _, kind := range []string{"snapshot", "ready", "change", "reset"} {
		ev, err := w.Next(within(5 * time.Second))
		check(err == nil && ev.Type == kind)
	}
	_, err = w.Next(within(100 * time.Millisecond))
	check(err == context.DeadlineExceeded)
	w.Close()

	w, err = Watch(k, WithServer("s"), WithSince(41))
	check(err == nil)
	n := 0
	check(w.Listen(within(5*time.Second), func(Event) bool { n++; return n < 2 }) == nil && n == 2)
	w.Close()

	w, err = WatchLast(k, WithServer("s"))
	check(err == nil)
	time.Sleep(500 * time.Millisecond) // a slow consumer
	for i := 0; i < 2; i++ {
		raw, err := w.Latest(within(200 * time.Millisecond))
		var r struct{ ID int }
		check(err == nil && json.Unmarshal(raw, &r) == nil && r.ID == 3)
	}
	w.Close()

	_, err = Watch("ak_bad.x", WithServer("s"))
	check(err != nil && strings.Contains(err.Error(), "key revoked"))
}
