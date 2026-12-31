package riemann

import (
	"os"
	"path/filepath"
	"testing"
)

// needsServer skips a live example while key/server are still the placeholders and no fake fetch is set.
func needsServer(t *testing.T) {
	if key == "ak_XXXX.XXXX" && os.Getenv("RIEMANN_FETCH") == "" {
		t.Skip("edit key and server in helpers_test.go (or point RIEMANN_FETCH to ../tools/fake-fetch.py)")
	}
}

func fakeFetchPath() string {
	p, _ := filepath.Abs(filepath.Join("..", "tools", "fake-fetch.py"))
	return p
}

// Same values as the CnR examples.
const (
	key    = "ak_XXXX.XXXX"
	server = "http://localhost:8080"
)
