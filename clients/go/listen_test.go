package riemann

// Same as watch_example.cnr.   go test -v -timeout 0 -run TestListen
// RIEMANN_MAX_EVENTS=N stops after N events.

import (
	"context"
	"encoding/json"
	"fmt"
	"os"
	"strconv"
	"testing"
)

func TestListen(t *testing.T) {
	needsServer(t)
	left, _ := strconv.Atoi(os.Getenv("RIEMANN_MAX_EVENTS"))
	if left == 0 && testing.Short() {
		t.Skip("listens forever")
	}
	w, err := Watch(key, WithServer(server))
	if err != nil {
		t.Fatal(err)
	}
	defer w.Close()
	fmt.Println("subscribed, waiting for changes...")
	show := func(label string, raw json.RawMessage) {
		var r map[string]any
		_ = json.Unmarshal(raw, &r)
		fmt.Printf("  %s id=%v  %v  price=%v\n", label, r["id"], r["product"], r["price"])
	}
	err = w.Listen(context.Background(), func(ev Event) bool {
		switch ev.Type {
		case "change":
			fmt.Printf("version %d: %d new/changed, %d removed\n", ev.Version, len(ev.Upsert), len(ev.Removed))
			for _, r := range ev.Upsert {
				show("NEW/CHANGED ", r)
			}
			for _, r := range ev.Removed {
				show("REMOVED     ", r)
			}
		case "reset":
			fmt.Println("the data was replaced as a whole: download again if you need it")
		}
		if left == 0 {
			return true
		}
		left--
		return left > 0 // false stops listening
	})
	if err != nil {
		t.Fatal(err)
	}
}
