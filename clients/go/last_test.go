package riemann

// Same as last_example.cnr: only the newest record.   go test -v -run TestLast$

import (
	"fmt"
	"testing"
)

func TestLast(t *testing.T) {
	needsServer(t)
	now, err := Last(key, server)
	if err != nil {
		t.Fatal(err)
	}
	m, _ := now.(map[string]any)
	fmt.Printf("newest right now: id=%v  %v  price=%v\n", m["id"], m["product"], m["price"])
}
