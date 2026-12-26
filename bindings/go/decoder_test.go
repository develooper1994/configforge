package configforge

import (
	"errors"
	"strings"
	"testing"
)

func decoded(text string, fn func(string) (string, error)) (string, error) {
	cfg, err := New().Memory("file", RankUserFile, map[string]any{"key": text}).
		DefineText("key", "", Sensitive).Decoder("vault", fn).Create()
	if err != nil {
		return "", err
	}
	defer cfg.Close()
	return cfg.Text("key")
}

func TestDecoder(t *testing.T) {
	got, err := decoded("a ${vault::x}", func(s string) (string, error) { return s + "y", nil })
	if err != nil || got != "a xy" {
		t.Errorf("%q, %v", got, err)
	}
	long := strings.Repeat("z", 9000)
	got, err = decoded("${vault::}", func(s string) (string, error) { return s + long, nil })
	if err != nil || got != long {
		t.Errorf("%d bytes, %v", len(got), err)
	}
	_, err = decoded("${vault::x}", func(string) (string, error) { return "", errors.New("another key") })
	if err == nil || !strings.Contains(err.Error(), "another key") {
		t.Errorf("an error is not said: %v", err)
	}
	_, err = decoded("${vault::TOP}", func(s string) (string, error) { panic(s) })
	if err == nil || strings.Contains(err.Error(), "TOP") {
		t.Errorf("a panic: %v", err)
	}
	if _, err = decoded("x", nil); err == nil {
		t.Error("no function is taken")
	}
	cfg, err := New().Memory("file", RankUserFile, map[string]any{"key": "${up::x}"}).
		DefineText("key", "").PlainDecoder("up", func(s string) (string, error) { return strings.ToUpper(s), nil }).Create()
	if err != nil {
		t.Fatal(err)
	}
	if got, _ := cfg.Text("key"); got != "X" {
		t.Errorf("%q", got)
	}
	cfg.Close()
	decoders.Range(func(_, _ any) bool {
		t.Error("a decoder is kept after its configuration")
		return false
	})
}
