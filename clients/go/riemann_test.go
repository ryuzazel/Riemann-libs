package riemann

// go test -v -count=1 -run TestRiemann

import (
	"fmt"
	"os"
	"testing"
)

func TestRiemann(t *testing.T) {
	const (
		key    = "ak_XXXX.XXXX"
		server = "http://localhost:8080"
	)
	if os.Getenv("RIEMANN_FETCH") == "" {
		os.Setenv("RIEMANN_FETCH", "../bin/fetch-linux-amd64")
	}

	data, err := Data(key, server)
	if err != nil {
		t.Fatal(err)
	}
	rows, ok := data.([]any)
	if !ok {
		t.Fatal("the data is not a list")
	}
	fmt.Println("rows:", len(rows))

	for _, sabor := range []string{"Pepperoni", "Margherita", "Mussarela"} {
		var soma float64
		qtd := 0
		for _, r := range rows {
			m, _ := r.(map[string]any)
			if m["sabor"] == sabor {
				preco, _ := m["preco"].(float64)
				soma += preco
				qtd++
			}
		}
		if qtd > 0 {
			fmt.Printf("media %s: %.2f\n", sabor, soma/float64(qtd))
		}
	}
}
