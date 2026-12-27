package main

import (
	"fmt"
	"io"
	"os"
	"strconv"
)

func main() {
	n, err := strconv.Atoi(os.Args[2])
	if err != nil {
		panic(err)
	}
	fmt.Println("ready")
	var b [1]byte
	if _, err := io.ReadFull(os.Stdin, b[:]); err != nil {
		panic(err)
	}
	fmt.Println(compute(os.Args[1], n))
	if _, err := io.ReadFull(os.Stdin, b[:]); err != nil {
		panic(err)
	}
}
