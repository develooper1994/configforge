package configforge

import (
	"os"
	"path/filepath"
	"testing"
)

func TestSearchUp(t *testing.T) {
	top := t.TempDir()
	deep := filepath.Join(top, "p", "a", "b")
	for _, d := range []string{deep, filepath.Join(top, "p", ".git")} {
		if err := os.MkdirAll(d, 0o755); err != nil {
			t.Fatal(err)
		}
	}
	for path, text := range map[string]string{"app.ini": "n = 9\n", "p/app.ini": "n = 1\n", "p/a/x.ini": "n = 2\n"} {
		if err := os.WriteFile(filepath.Join(top, path), []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	for _, c := range []struct {
		files, roots []string
		want         int64
	}{
		{[]string{"app.ini"}, nil, 1},
		{[]string{"app.ini", "x.ini"}, nil, 2},
		{[]string{"app.ini"}, []string{"b"}, 0},
		{[]string{"app.ini"}, []string{"no-such-marker"}, 0},
	} {
		cfg, err := New().DefineInt("n", 0, 0, 100).SearchUp("project", RankUserFile, deep, c.files, c.roots, Optional).Create()
		if err != nil {
			t.Fatal(err)
		}
		if got := num(t, cfg); got != c.want {
			t.Errorf("%v %v: %d", c.files, c.roots, got)
		}
		cfg.Close()
	}
	if _, err := New().SearchUp("p", RankUserFile, "rel", []string{"app.ini"}, nil).Create(); err == nil {
		t.Error("a relative directory")
	}
}

func TestAppFiles(t *testing.T) {
	cfg, err := New().DefineInt("n", 3, 0, 100).AppFiles("cf-no-such-program", "ini").Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if num(t, cfg) != 3 {
		t.Error("the default")
	}
	if _, err := New().AppFiles("..", "ini").Create(); err == nil {
		t.Error("no program's name")
	}
}

func num(t *testing.T, cfg *Config) int64 {
	t.Helper()
	n, err := cfg.Int("n")
	if err != nil {
		t.Fatal(err)
	}
	return n
}
