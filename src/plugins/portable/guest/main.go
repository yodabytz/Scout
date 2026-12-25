// This interpreter runs inside a WASI instance without filesystem or network access.
package main

import (
	"encoding/json"
	"fmt"
	"github.com/dop251/goja"
	"io"
	"math"
	"os"
)

func evaluate() bool {
	const maxInput = 8 << 20
	data, err := io.ReadAll(io.LimitReader(os.Stdin, maxInput+1))
	var envelope struct {
		Script string
		Input  json.RawMessage
	}
	if err != nil || len(data) > maxInput || json.Unmarshal(data, &envelope) != nil {
		return false
	}
	vm := goja.New()
	vm.SetMaxCallStackSize(1024)
	parse, _ := goja.AssertFunction(vm.Get("JSON").ToObject(vm).Get("parse"))
	stringify, _ := goja.AssertFunction(vm.Get("JSON").ToObject(vm).Get("stringify"))
	input, err := parse(goja.Undefined(), vm.ToValue(string(envelope.Input)))
	if err != nil {
		return false
	}
	last := -1
	vm.Set("progress", func(value float64) {
		if !math.IsNaN(value) && value >= 0 && value <= 100 && int(value) > last {
			last = int(value)
			fmt.Printf("{\"progress\":%d}\n", last)
		}
	})
	if _, err = vm.RunString(envelope.Script); err != nil {
		return false
	}
	run, ok := goja.AssertFunction(vm.Get("run"))
	if !ok {
		return false
	}
	output, err := run(goja.Undefined(), input)
	if err != nil {
		return false
	}
	encoded, err := stringify(goja.Undefined(), output)
	if err != nil || goja.IsUndefined(encoded) {
		return false
	}
	raw := encoded.String()
	if len(raw) > 4<<20 {
		return false
	}
	fmt.Printf("{\"result\":%s}\n", raw)
	return true
}

func main() {
	if !evaluate() {
		os.Exit(1)
	}
}
