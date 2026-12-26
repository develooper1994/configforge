package configforge

import (
	"errors"
	"net/netip"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"
)

type peer struct {
	Host string
	Load float32 `default:"0.5"`
}

type window struct {
	Token  *string `cf:",secret"`
	Width  int     `default:"640"`
	Verb   string  `cf:",oneof=serve|build" default:"serve"`
	Wait   time.Duration
	Addr   netip.Addr `default:"::1"`
	Recent []string
	Peers  []peer `cf:",optional"`
	By     map[string]peer
	Labels map[string]string
	Note   string `cf:",optional"`
}

func windowOpen(t *testing.T, path string) (*Config, window) {
	t.Helper()
	w := window{Wait: 5 * time.Second, Recent: []string{"z"}}
	cfg, err := New().Overrides("user", RankUserFile, path).DefineStructUnder("ui", &w).Create()
	if err != nil {
		t.Fatal(err)
	}
	if err := cfg.FillUnder("ui", &w); err != nil {
		t.Fatal(err)
	}
	return cfg, w
}

func TestWrittenBack(t *testing.T) {
	path := filepath.Join(t.TempDir(), "window.json")
	cfg, w := windowOpen(t, path)
	none := cfg.Edit("user").SetStructUnder("ui", &w)
	if none.Len() != 0 {
		t.Fatal(none.Len())
	}
	none.Close()

	token := "hunter2"
	w.Token, w.Width, w.Verb, w.Wait = &token, 800, "build", 1500*time.Millisecond
	w.Addr, w.Recent = netip.MustParseAddr("10.0.0.1"), []string{"a", "b"}
	w.Peers = []peer{{"h", 0.1}, {"i", 0.5}}
	w.By, w.Labels = map[string]peer{"x": {"j", 2}}, map[string]string{"k": "v", "l": "w"}
	if err := cfg.Edit("user").SetStructUnder("ui", &w).Commit("test"); err != nil {
		t.Fatal(err)
	}
	cfg.Close()

	cfg, again := windowOpen(t, path)
	defer cfg.Close()
	if !reflect.DeepEqual(w, again) {
		t.Fatalf("%+v\n%+v", w, again)
	}
	if load, err := cfg.Real("ui.peers.0.load"); err != nil || load != 0.1 {
		t.Fatal(load, err)
	}
	if at := cfg.Where("ui.peers.1.load"); at == "" {
		t.Fatal("a list goes whole")
	}

	again.Token, again.Recent = nil, []string{"b"}
	again.Peers, again.Labels = again.Peers[1:], map[string]string{"l": "w"}
	if err := cfg.Edit("user").SetStructUnder("ui", &again).Commit(""); err != nil {
		t.Fatal(err)
	}
	last, w := windowOpen(t, path)
	defer last.Close()
	if !reflect.DeepEqual(w, again) {
		t.Fatalf("%+v\n%+v", w, again)
	}
}

// The last struct says: a list given in an edit and then given empty is none again.
func TestWrittenTwice(t *testing.T) {
	cfg, w := windowOpen(t, filepath.Join(t.TempDir(), "window.json"))
	defer cfg.Close()
	w.Peers = []peer{{"h", 0.1}}
	e := cfg.Edit("user").SetStructUnder("ui", &w)
	defer e.Close()
	if e.Len() == 0 {
		t.Fatal("no change")
	}
	w.Peers = nil
	if n := e.SetStructUnder("ui", &w).Len(); n != 0 {
		t.Fatal(n)
	}
}

func TestEditRefusals(t *testing.T) {
	path := filepath.Join(t.TempDir(), "window.json")
	cfg, w := windowOpen(t, path)
	w.Labels = map[string]string{"a.b": "x"}
	var e *Error
	if err := cfg.Edit("user").SetStructUnder("ui", &w).Commit(""); !errors.As(err, &e) || e.Key != "ui.labels" {
		t.Fatal(err)
	}
	for _, bad := range []*Edit{
		cfg.Edit("nobody").Set("ui.width", 1),
		cfg.Edit("user").Set("ui.width", nil),
		cfg.Edit("user").Set("ui.width", []int{1}),
		cfg.Edit("user").Set("ui\x00", 1),
		cfg.Edit("user").Set("ui.verb", "a\x00"),
		cfg.Edit("user").Set("ui.verb", "fly"),
		cfg.Edit("us\x00er"),
		cfg.Edit("user").SetStruct(w),
	} {
		if bad.Commit("") == nil {
			t.Error("it was committed")
		}
	}
	e1 := cfg.Edit("user").Set("ui.width", 7).Set("ui.recent.count", 0).Unset("ui.verb")
	if e1.Len() != 3 {
		t.Fatal(e1.Len())
	}
	if err := e1.Commit(""); err != nil {
		t.Fatal(err)
	}
	if e1.Commit("") == nil {
		t.Fatal("it was committed twice")
	}
	late := cfg.Edit("user").Set("ui.width", 8)
	cfg.Close()
	if err := late.Changes(0).Commit(""); err != ErrClosed {
		t.Fatal(err)
	}
	if err := cfg.Edit("user").Commit(""); err != ErrClosed {
		t.Fatal(err)
	}
}

// A name of a map stays when the program has nothing to say of it but what it is not.
func TestMapNameWithUnknownStays(t *testing.T) {
	type site struct {
		Host string   `cf:",optional"`
		Tags []string `cf:",optional"`
	}
	type settings struct {
		Sites map[string]site
	}
	path := filepath.Join(t.TempDir(), "sites.json")
	was := `{"sites": {"a": {"unknown": "keep"}}}`
	if err := os.WriteFile(path, []byte(was), 0o600); err != nil {
		t.Fatal(err)
	}
	var s settings
	cfg, err := New().Overrides("user", RankUserFile, path).Unknown(UnknownIgnore).DefineStruct(&s).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if err := cfg.Fill(&s); err != nil {
		t.Fatal(err)
	}
	if len(s.Sites) != 1 {
		t.Fatal(s)
	}
	e := cfg.Edit("user").SetStruct(&s)
	if e.Len() != 0 {
		t.Fatal(e.Len())
	}
	if err := e.Commit(""); err != nil {
		t.Fatal(err)
	}
	if now, _ := os.ReadFile(path); !strings.Contains(string(now), `"unknown": "keep"`) {
		t.Fatal(string(now))
	}
}
