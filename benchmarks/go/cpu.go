//go:build !network

package main

import (
	"encoding/json"
	"os"
	"strings"
)

func step(x int64) int64 { return (x*7 + 11) % 997 }

func compute(task string, n int) int64 {
	var total int64
	switch task {
	case "counter":
		for i := 0; i < n; i++ {
			total += int64(i)
		}
	case "range":
		for i := range n {
			total += int64(i)
		}
	case "histogram":
		counts := map[int]int{}
		for i := range n {
			counts[i%1000]++
		}
		for _, v := range counts {
			total += int64(v)
		}
	case "lists":
		items := []int{}
		for i := range n {
			items = append(items, i)
		}
		for _, v := range items {
			total += int64(v)
		}
	case "text":
		chars := []rune(strings.Repeat("abёж🐾", n))
		for _, v := range chars {
			if v == 'ё' {
				total++
			}
		}
	case "cycles":
		for i := range n {
			a := map[string]any{"items": []int{i}}
			a["cycle"] = a
			total += int64(a["items"].([]int)[0])
		}
	case "functions":
		for i := range n {
			total += step(int64(i))
		}
	case "json":
		payload := []byte(os.Args[3])
		for range n {
			var obj any
			if err := json.Unmarshal(payload, &obj); err != nil {
				panic(err)
			}
			b, err := json.Marshal(obj)
			if err != nil || string(b) != os.Args[3] {
				panic("JSON round trip")
			}
			total += int64(len(b))
		}
	default:
		panic(task)
	}
	return total
}
