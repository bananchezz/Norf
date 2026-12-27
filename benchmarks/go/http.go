//go:build network

package main

import (
	"io"
	"net/http"
	"os"
	"time"
)

func compute(task string, n int) int64 {
	var total int64
	client := &http.Client{Timeout: 5 * time.Second}
	get := func() int64 {
		resp, err := client.Get(os.Args[3])
		if err != nil {
			panic(err)
		}
		defer resp.Body.Close()
		b, err := io.ReadAll(resp.Body)
		if err != nil || resp.StatusCode != 200 || string(b) != "42" {
			panic("HTTP response")
		}
		return int64(len(b))
	}
	if task == "http" {
		for range n {
			total += get()
		}
	} else {
		result := make(chan int64, n)
		for range n {
			go func() { result <- get() }()
		}
		for range n {
			total += <-result
		}
	}
	return total
}
