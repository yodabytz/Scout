package main

import (
	"context"
	"crypto/rand"
	"github.com/tetratelabs/wazero"
	"github.com/tetratelabs/wazero/imports/wasi_snapshot_preview1"
	"os"
	"path/filepath"
	"time"
)

func execute() error {
	path, err := os.Executable()
	if err != nil {
		return err
	}
	module, err := os.ReadFile(filepath.Join(filepath.Dir(path), "scout-plugin-engine.wasm"))
	if err != nil {
		return err
	}
	ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancel()
	runtime := wazero.NewRuntimeWithConfig(ctx, wazero.NewRuntimeConfigInterpreter().WithMemoryLimitPages(4096).WithCloseOnContextDone(true))
	defer runtime.Close(context.Background())
	if _, err = wasi_snapshot_preview1.Instantiate(ctx, runtime); err != nil {
		return err
	}
	_, err = runtime.InstantiateWithConfig(ctx, module, wazero.NewModuleConfig().WithSysWalltime().WithSysNanotime().WithRandSource(rand.Reader).
		WithStdin(os.Stdin).WithStdout(os.Stdout))
	return err
}

func main() {
	if execute() != nil {
		os.Exit(1)
	}
}
