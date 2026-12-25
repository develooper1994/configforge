package configforge

import (
	"errors"
	"math"
	"net/netip"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"
)

type server struct {
	Host    string        `default:"0.0.0.0"`
	Port    uint16        `cf:"port,min=1,restart" default:"8080" doc:"where to listen"`
	Timeout time.Duration `cf:",min=1s,max=1h" default:"30s"`
}

type settings struct {
	Token     string `cf:",secret"`
	Server    server
	LogLevel  string          `cf:",oneof=debug|info" default:"info"`
	Workers   *int            `cf:",min=1,max=64"`
	Peer      netip.Addr      `default:"127.0.0.1"`
	Peers     []netip.Addr    `cf:"allowed"`
	Ports     []int           `default:"80, 443"`
	Extra     []string        `default:""`
	Rate      float64         `cf:",max=1" default:"0.5"`
	Verbose   bool            `cf:",optional"`
	Alt       *netip.Addr     // nil when unset
	HTTPProxy string          `cf:",optional"`
	Skipped   map[string]int  `cf:"-"`
	hidden    int             //nolint:unused
	Offsets   []time.Duration `default:"1s,2s"`
}

func with(values map[string]any) *Builder {
	return New().Memory("file", RankUserFile, values).Unknown(UnknownReject)
}

func TestLoadDefaults(t *testing.T) {
	s := settings{Peers: []netip.Addr{netip.MustParseAddr("::1")}}
	if err := LoadFrom(&s, with(map[string]any{"token": "t"})); err != nil {
		t.Fatal(err)
	}
	want := settings{Token: "t", Server: server{"0.0.0.0", 8080, 30 * time.Second},
		LogLevel: "info", Peer: netip.MustParseAddr("127.0.0.1"),
		Peers: []netip.Addr{netip.MustParseAddr("::1")}, Ports: []int{80, 443},
		Extra: []string{}, Rate: 0.5, Offsets: []time.Duration{time.Second, 2 * time.Second}}
	if !reflect.DeepEqual(s, want) {
		t.Fatalf("got  %+v\nwant %+v", s, want)
	}
}

func TestLoadValues(t *testing.T) {
	var s settings
	err := LoadFrom(&s, with(map[string]any{"token": "t", "server.port": 9, "server.timeout": "1m30s",
		"log_level": "debug", "workers": 3, "peer": "10.0.0.1", "allowed.count": 1, "allowed.0": "::2",
		"ports.count": 0, "rate": 0.25, "verbose": true, "alt": "::3", "http_proxy": "p"}))
	if err != nil {
		t.Fatal(err)
	}
	if s.Server.Port != 9 || s.Server.Timeout != 90*time.Second || s.LogLevel != "debug" ||
		s.Workers == nil || *s.Workers != 3 || s.Peer.String() != "10.0.0.1" ||
		len(s.Peers) != 1 || s.Peers[0].String() != "::2" || len(s.Ports) != 0 ||
		s.Rate != 0.25 || !s.Verbose || s.Alt == nil || s.Alt.String() != "::3" || s.HTTPProxy != "p" {
		t.Fatalf("got %+v", s)
	}
}

func TestLoadRefusals(t *testing.T) {
	for _, c := range []struct {
		values    map[string]any
		key, says string
	}{
		{map[string]any{}, "token", "required"},
		{map[string]any{"server.port": 0}, "server.port", "1..65535"},
		{map[string]any{"server.port": 65536}, "server.port", "1..65535"},
		{map[string]any{"server.timeout": "2h"}, "server.timeout", "outside"},
		{map[string]any{"log_level": "loud"}, "log_level", "debug info"},
		{map[string]any{"workers": 65}, "workers", "1..64"},
		{map[string]any{"peer": "nowhere"}, "peer", "file: peer: ParseAddr"},
		{map[string]any{"rate": 1.5}, "rate", "outside"},
		{map[string]any{"nope": 1}, "nope", "nope"},
	} {
		s := settings{Peers: []netip.Addr{netip.MustParseAddr("::1")}}
		if c.key != "token" {
			c.values["token"] = "t"
		}
		before := s
		e := refusal(t, LoadFrom(&s, with(c.values)))
		if e.Key != c.key || !strings.Contains(e.Message, c.says) {
			t.Errorf("%v: key %q, message %q; want %q and %q", c.values, e.Key, e.Message, c.key, c.says)
		}
		if !reflect.DeepEqual(s, before) {
			t.Errorf("%v: the struct was changed: %+v", c.values, s)
		}
		if missing := errors.Is(e, ErrMissing); missing != (c.key == "token") {
			t.Errorf("%v: errors.Is(ErrMissing) is %v", c.values, missing)
		}
	}
}

// The place is the file's line, and a secret's refusal says nothing of it.
func TestLoadTables(t *testing.T) {
	type path struct {
		Name string
		Max  uint8 `default:"10"`
	}
	type upstream struct {
		Host string
		Port uint16   `cf:",min=1" default:"80"`
		Tags []string `default:"x"`
		TLS  struct {
			Key *string `cf:",secret"`
		}
		Path []path `cf:",optional"`
	}
	type balancer struct {
		Upstream []upstream `cf:",min=1,max=2" doc:"the servers"`
		Spare    []path     `cf:",optional"`
	}
	load := func(text string) (b balancer, err error) {
		file := filepath.Join(t.TempDir(), "b.json")
		if err := os.WriteFile(file, []byte(text), 0o600); err != nil {
			t.Fatal(err)
		}
		return b, LoadFrom(&b, New().File("file", RankUserFile, file).Unknown(UnknownReject))
	}
	got, err := load(`{"upstream":[{"host":"a","tags":["p","q"],"tls":{"key":"k"},
		"path":[{"name":"/"},{"name":"/x","max":3}]},{"host":"b","port":9}]}`)
	if err != nil {
		t.Fatal(err)
	}
	key := "k"
	first := upstream{Host: "a", Port: 80, Tags: []string{"p", "q"}, Path: []path{{"/", 10}, {"/x", 3}}}
	first.TLS.Key = &key
	want := balancer{Upstream: []upstream{first, {Host: "b", Port: 9, Tags: []string{"x"}}}}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("got  %+v\nwant %+v", got, want)
	}
	for text, key := range map[string]string{
		`{"upstream":[{"host":"a"},{}]}`:                             "upstream.1.host",
		`{"upstream":[{"host":"a","port":0}]}`:                       "upstream.0.port",
		`{"upstream":[{"host":"a","path":[{"name":"","max":256}]}]}`: "upstream.0.path.0.max",
		`{"upstream":[{"host":"a","hots":1}]}`:                       "upstream.0.hots",
		`{"upstream":[{"host":"a"},{"host":"b"},{"host":"c"}]}`:      "upstream.count",
		`{}`: "upstream.count",
	} {
		var e *Error
		if _, err := load(text); !errors.As(err, &e) || e.Key != key {
			t.Errorf("%s: %v", text, err)
		}
	}
	full := balancer{Upstream: []upstream{{Host: "a"}}}
	if err := LoadFrom(&full, New()); err == nil {
		t.Error("a list of tables with a default")
	}
}

type nested struct{ In map[string]nested }

func TestLoadMaps(t *testing.T) {
	type up struct {
		Host string
		Port int      `cf:",min=1,max=65535" default:"80"`
		Tags []string `default:""`
	}
	type name string
	type maps struct {
		Server map[string]up
		Labels map[name]int `cf:",min=1,max=9"`
		In     struct {
			Far map[string]struct{ Wait time.Duration } `cf:"away"`
		}
	}
	var s maps
	err := LoadFrom(&s, with(map[string]any{
		"server.beta.host": "b", "server.alpha.host": "a", "server.alpha.port": 9,
		"server.beta.tags.count": 1, "server.beta.tags.0": "x", "labels.one": 1,
		"in.away.x.wait": 1500}))
	if err != nil {
		t.Fatal(err)
	}
	if len(s.Server) != 2 || s.Server["alpha"].Port != 9 || s.Server["beta"].Port != 80 ||
		s.Server["beta"].Host != "b" || len(s.Server["beta"].Tags) != 1 {
		t.Errorf("%+v", s.Server)
	}
	if len(s.Labels) != 1 || s.Labels["one"] != 1 || s.In.Far["x"].Wait != 1500*time.Millisecond {
		t.Errorf("%+v, %+v", s.Labels, s.In)
	}
	s = maps{}
	if err := LoadFrom(&s, New()); err != nil || s.Server == nil || len(s.Server) != 0 {
		t.Errorf("none: %+v, %v", s, err)
	}
	for key, values := range map[string]map[string]any{
		"server.a.host": {"server.a.port": 1},
		"server.a.nope": {"server.a.host": "a", "server.a.nope": 1},
		"labels.x":      {"labels.x": 10},
	} {
		if e := refusal(t, LoadFrom(&maps{}, with(values))); e.Key != key {
			t.Errorf("%s: %+v", key, e)
		}
	}
}

func TestLoadPlace(t *testing.T) {
	path := filepath.Join(t.TempDir(), "app.ini")
	if err := os.WriteFile(path, []byte("a = 1\npeer = hunter2\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	var plain struct {
		A    int
		Peer netip.Addr
	}
	e := refusal(t, LoadFrom(&plain, New().File("app", RankUserFile, path)))
	if !strings.Contains(e.Message, "app.ini:2") || !strings.Contains(e.Message, "hunter2") {
		t.Fatalf("message %q", e.Message)
	}
	var secret struct {
		A    int
		Peer netip.Addr `cf:",secret"`
	}
	e = refusal(t, LoadFrom(&secret, New().File("app", RankUserFile, path)))
	if strings.Contains(e.Message, "hunter2") || strings.Contains(e.Message, "ParseAddr") {
		t.Fatalf("a secret in %q", e.Message)
	}
}

type loud int

func (l *loud) UnmarshalText(b []byte) error { return errors.New("no loud is " + string(b)) }

// Get has no tag to go by, and asks the contract.
func TestGetHidesASecret(t *testing.T) {
	var s struct {
		Token string `cf:",secret"`
		Up    []struct {
			Key string `cf:",secret"`
		} `cf:",optional"`
	}
	c, err := New().Memory("m", RankUserFile, map[string]any{
		"token": "hunter2", "up.0.key": "hunter2", "up.count": 1}).DefineStruct(&s).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer c.Close()
	for _, key := range []string{"token", "up.0.key"} {
		_, made := Get[loud](c, key)
		_, addr := Get[netip.Addr](c, key)
		for _, err := range []error{made, addr} {
			if e := refusal(t, err); strings.Contains(e.Message, "hunter2") {
				t.Fatalf("a secret in %q", e.Message)
			}
		}
	}
}

type itself struct{ In []int }

func TestLoadFormat(t *testing.T) {
	type formats struct {
		URL   string   `cf:",format=uri" default:"https://example.org/"`
		Peers []string `cf:",format=ipv4,optional"`
	}
	var s formats
	if err := LoadFrom(&s, with(map[string]any{"peers.count": 1, "peers.0": "10.0.0.1"})); err != nil {
		t.Fatal(err)
	}
	for key, value := range map[string]string{"url": "example.org", "peers": "here"} {
		values := map[string]any{key: value}
		if key == "peers" {
			values = map[string]any{"peers.count": 1, "peers.0": value}
		}
		e := refusal(t, LoadFrom(&s, with(values)))
		if !strings.Contains(e.Message, "not in the format") {
			t.Errorf("%s: %s", key, e.Message)
		}
	}
}

func TestLoadStep(t *testing.T) {
	type steps struct {
		Block int     `cf:",step=512" default:"4096"`
		Sizes []uint8 `cf:",step=8,unique,optional"`
	}
	for _, c := range []struct {
		block, last int
		says        string
	}{{1024, 16, ""}, {1000, 16, "not a multiple of 512"}, {1024, 12, "not a multiple of 8"},
		{1024, 8, "'sizes.1' has the value of 'sizes.0'"}} {
		var s steps
		err := LoadFrom(&s, with(map[string]any{"block": c.block, "sizes.count": 2,
			"sizes.0": 8, "sizes.1": c.last}))
		if c.says == "" {
			if err != nil {
				t.Fatal(err)
			}
		} else if e := refusal(t, err); !strings.Contains(e.Message, c.says) {
			t.Errorf("%v: %s", c, e.Message)
		}
	}
}

func TestLoadDefinitions(t *testing.T) {
	for _, c := range []struct {
		v    any
		says string
	}{
		{&struct {
			N int8 `cf:",max=300"`
		}{}, "wider than a int8"},
		{&struct {
			N []struct{ A int } `cf:",secret"`
		}{}, "a list of tables is no secret"},
		{&struct {
			N int `cf:",format=uri"`
		}{}, "its type has no format"},
		{&struct {
			S string `cf:",format=ipv5"`
		}{}, `no format is called "ipv5"`},
		{&struct {
			S string `cf:",step=3"`
		}{}, "its type has no step"},
		{&struct {
			N int `cf:",step=0"`
		}{}, "a number from 1"},
		{&struct {
			N int `cf:",unique"`
		}{}, "its type has no unique"},
		{&struct {
			N int `cf:",least=3"`
		}{}, `no option "least=3"`},
		{&struct {
			N int `default:"x"`
		}{}, "its default"},
		{&struct {
			S string `cf:",min=3"`
		}{}, "has no min"},
		{&struct {
			N int8 `default:"200"`
		}{}, "outside"},
		{&struct {
			D time.Duration `default:"1500us"`
		}{}, "whole number of milliseconds"},
		{&struct {
			A netip.Addr `default:"nowhere"`
		}{}, "ParseAddr"},
		{&struct{ M map[int]int }{}, "UnmarshalText"},
		{&struct{ M map[string][]int }{}, "UnmarshalText"},
		{&struct{ M map[string]int }{map[string]int{"a": 1}}, "a map has no default"},
		{&struct {
			M map[string]int `default:"1"`
		}{}, "a map has no default"},
		{&struct {
			M map[string]server `cf:",min=1"`
		}{}, "takes a name alone"},
		{&struct{ M map[string]nested }{}, "a struct inside itself"},
		{&struct{ P *itself }{}, "UnmarshalText"},
		{&struct {
			N uint64
		}{math.MaxUint64}, "greatest integer"},
		{&struct {
			n int `cf:"n"`
		}{}, "not exported"},
		{&struct {
			S string `default:"a\x00b"`
		}{}, "NUL"},
		{struct{}{}, "a pointer to a struct"},
		{nil, "a pointer to a struct"},
		{(*server)(nil), "a pointer to a struct"},
	} {
		if e := refusal(t, LoadFrom(c.v, New())); !strings.Contains(e.Message, c.says) {
			t.Errorf("%T: %q, want %q", c.v, e.Message, c.says)
		}
	}
}

func TestLoadTwoHalves(t *testing.T) {
	s := settings{Peers: []netip.Addr{netip.MustParseAddr("::1")}}
	cfg, err := with(map[string]any{"token": "hunter2"}).DefineStruct(&s).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if err := cfg.Fill(&s); err != nil || s.Token != "hunter2" {
		t.Fatalf("%+v, %v", s, err)
	}
	if why, _ := cfg.Explain("token"); strings.Contains(why, "hunter2") {
		t.Fatalf("a secret in %q", why)
	}
	if cfg.Where("token") != "file" || cfg.Where("nope") != "" {
		t.Fatalf("Where: %q, %q", cfg.Where("token"), cfg.Where("nope"))
	}
}

func TestLoadApp(t *testing.T) {
	t.Setenv("GOLOAD_NAME", "from env")
	old := os.Args
	defer func() { os.Args = old }()
	os.Args = []string{"goload", "--port=7070"}
	s := struct {
		Name string
		Port int
	}{Port: 1}
	if err := Load(&s, "goload"); err != nil || s.Name != "from env" || s.Port != 7070 {
		t.Fatalf("%+v, %v", s, err)
	}
}

func TestGet(t *testing.T) {
	cfg, err := New().Memory("m", RankUserFile, map[string]any{"n": 300, "r": 1.5, "b": true, "s": "::1",
		"l.count": 2, "l.0": "a", "l.1": "b", "m.a": "x"}).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if v, err := Get[int](cfg, "n"); v != 300 || err != nil {
		t.Errorf("int %v, %v", v, err)
	}
	if v, err := Get[time.Duration](cfg, "n"); v != 300*time.Millisecond || err != nil {
		t.Errorf("duration %v, %v", v, err)
	}
	if v, err := Get[float32](cfg, "r"); v != 1.5 || err != nil {
		t.Errorf("float32 %v, %v", v, err)
	}
	if v, err := Get[bool](cfg, "b"); !v || err != nil {
		t.Errorf("bool %v, %v", v, err)
	}
	if v, err := Get[netip.Addr](cfg, "s"); v.String() != "::1" || err != nil {
		t.Errorf("address %v, %v", v, err)
	}
	if v, err := Get[[]string](cfg, "l"); len(v) != 2 || v[1] != "b" || err != nil {
		t.Errorf("list %v, %v", v, err)
	}
	if v, err := Get[map[string]string](cfg, "m"); len(v) != 1 || v["a"] != "x" || err != nil {
		t.Errorf("map %v, %v", v, err)
	}
	if _, err := Get[map[string]int](cfg, "gone"); !errors.Is(err, ErrMissing) {
		t.Errorf("absent map: %v", err)
	}
	if v, err := Get[int8](cfg, "n"); v != 0 || err == nil || errors.Is(err, ErrMissing) {
		t.Errorf("int8 %v, %v", v, err)
	}
	if _, err := Get[int](cfg, "gone"); !errors.Is(err, ErrMissing) {
		t.Errorf("absent: %v", err)
	}
	if _, err := Get[*int](cfg, "gone"); !errors.Is(err, ErrMissing) {
		t.Errorf("absent pointer: %v", err)
	}
	if _, err := Get[[]int](cfg, "gone"); !errors.Is(err, ErrMissing) {
		t.Errorf("absent list: %v", err)
	}
	if _, err := Get[struct{}](cfg, "n"); err == nil {
		t.Error("a struct is not a value")
	}
	if GetOr(cfg, "n", 1) != 300 || GetOr(cfg, "gone", 7) != 7 || GetOr[int8](cfg, "n", 7) != 7 {
		t.Error("GetOr")
	}
}

func TestKeyName(t *testing.T) {
	for name, key := range map[string]string{"Port": "port", "ServerPort": "server_port",
		"HTTPPort": "http_port", "ID": "id", "UserID": "user_id", "TLS13Cert": "tls13_cert", "A_B": "a_b"} {
		if got := keyName(name); got != key {
			t.Errorf("%s is %s, want %s", name, got, key)
		}
	}
}

func TestUnder(t *testing.T) {
	type cache struct {
		Dir  string
		Size int `default:"64"`
		Up   map[string]int
	}
	var a, b cache
	src := with(map[string]any{"cache.a.dir": "/a", "cache.b.dir": "/b", "cache.b.size": 2, "cache.b.up.x": 1})
	cfg, err := src.DefineStructUnder("cache.a", &a).DefineStructUnder("cache.b", &b).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if err := errors.Join(cfg.FillUnder("cache.a", &a), cfg.FillUnder("cache.b", &b)); err != nil {
		t.Fatal(err)
	}
	if a.Dir != "/a" || a.Size != 64 || b.Dir != "/b" || b.Size != 2 || b.Up["x"] != 1 {
		t.Fatal(a, b)
	}
	_, err = New().DefineStructUnder("cache.c", &cache{}).Create()
	var e *Error
	if !errors.As(err, &e) || e.Key != "cache.c.dir" {
		t.Fatal(err)
	}
}
