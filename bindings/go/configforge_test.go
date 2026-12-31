package configforge

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
)

// The port the tests define: 8080 by default, 1 to 65535.
func port() *Builder {
	return New().DefineInt("server.port", 8080, 1, 65535)
}

func refusal(t *testing.T, err error) *Error {
	t.Helper()
	var e *Error
	if !errors.As(err, &e) {
		t.Fatalf("want an *Error, got %T: %v", err, err)
	}
	return e
}

func TestDefaults(t *testing.T) {
	cfg, err := port().Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	v, err := cfg.Int("server.port")
	if err != nil || v != 8080 {
		t.Fatalf("server.port = %d, %v; want 8080", v, err)
	}
}

func TestMemoryWins(t *testing.T) {
	cfg, err := port().Memory("override", RankUserFile, map[string]any{"server.port": 9090}).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if v, err := cfg.Int("server.port"); err != nil || v != 9090 {
		t.Fatalf("server.port = %d, %v; want 9090", v, err)
	}
	if !cfg.Has("server.port") || cfg.Has("server.host") {
		t.Fatal("Has: server.port is there, server.host is not")
	}
}

// What the Python and .NET bindings read for the same input.
func TestRangeRefused(t *testing.T) {
	_, err := port().Memory("m", RankUserFile, map[string]any{"server.port": 70000}).Create()
	e := refusal(t, err)
	if e.Name != "validate" || e.Key != "server.port" || e.Code == 0 {
		t.Fatalf("got %+v", e)
	}
	if e.Message != "server.port: 70000 is outside 1..65535" {
		t.Fatalf("message %q", e.Message)
	}
	if e.Error() != e.Message {
		t.Fatalf("Error() %q is not the message", e.Error())
	}
}

// The members after the inline store (line, column, reason) are what a
// parse error fills.
func TestPlaceOfAParseError(t *testing.T) {
	// A name of its own directory: Source holds 63 bytes, and the temporary
	// directory of macOS alone has more.
	const path = "bad.json"
	was, err := os.Getwd()
	if err != nil {
		t.Fatal(err)
	}
	dir := t.TempDir()
	if err := os.Chdir(dir); err != nil {
		t.Fatal(err)
	}
	defer func() { _ = os.Chdir(was) }()
	if err := os.WriteFile(path, []byte("{\n  \"a\": 1,\n  \"b\": }\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	_, err = New().File("f", RankUserFile, path).Create()
	e := refusal(t, err)
	if e.Name != "source" || e.Source != path || e.Line != 3 || e.Col != 8 || e.Reason != "syntax" {
		t.Fatalf("got %+v", e)
	}
	if !strings.HasPrefix(e.Message, path+":3:8: ") {
		t.Fatalf("message %q", e.Message)
	}
}

func TestOptionalFile(t *testing.T) {
	missing := filepath.Join(t.TempDir(), "absent.json")
	if _, err := port().File("f", RankUserFile, missing).Create(); err == nil {
		t.Fatal("a missing file is refused")
	}
	cfg, err := port().File("f", RankUserFile, missing, Optional).Create()
	if err != nil {
		t.Fatal(err)
	}
	cfg.Close()
}

func TestFoldNames(t *testing.T) {
	path := filepath.Join(t.TempDir(), "job.json")
	if err := os.WriteFile(path, []byte(`{"creation date": "a"}`), 0o600); err != nil {
		t.Fatal(err)
	}
	cfg, err := New().File("f", RankUserFile, path, FoldNames).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if s, err := cfg.Text("creation_date"); err != nil || s != "a" {
		t.Fatalf("creation_date is %q, %v", s, err)
	}
	if _, err := New().File("f", RankUserFile, path, FoldNames, CompressedGzip).Create(); err == nil {
		t.Fatal("a text is not gzip")
	}
}

func TestTypes(t *testing.T) {
	cfg, err := New().
		DefineBool("debug", false).
		DefineText("name", "x").
		DefineReal("gain", 0.5, 0, 1).
		Memory("m", RankUserFile, map[string]any{"debug": true, "name": "api", "gain": 0.25}).
		Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if b, err := cfg.Bool("debug"); err != nil || !b {
		t.Fatalf("debug = %v, %v", b, err)
	}
	if s, err := cfg.Text("name"); err != nil || s != "api" {
		t.Fatalf("name = %q, %v", s, err)
	}
	if r, err := cfg.Real("gain"); err != nil || r != 0.25 {
		t.Fatalf("gain = %v, %v", r, err)
	}
	if _, err := cfg.Int("absent"); err == nil {
		t.Fatal("a key that is not there is refused")
	}
}

func TestMemoryType(t *testing.T) {
	_, err := port().Memory("m", RankUserFile, map[string]any{"server.port": []int{1}}).Create()
	e := refusal(t, err)
	if e.Name != "argument" || e.Key != "server.port" {
		t.Fatalf("got %+v", e)
	}
}

// The Python binding's schema test, in Go.
const schemaText = `{"$schema": "https://json-schema.org/draft/2020-12/schema",
 "type": "object",
 "properties": {"server": {"type": "object", "properties": {
  "port": {"type": "integer", "minimum": 1, "maximum": 65535, "default": 8080}}}}}`

// A float64 equal to an integer stays a real, defined or not.
func TestMemoryReal(t *testing.T) {
	for _, x := range []float64{1, -3, 1e6, 1e21, 2.5} {
		cfg, err := New().Memory("m", RankOverride, map[string]any{"gain": x}).Create()
		if err != nil {
			t.Fatal(err)
		}
		if r, err := cfg.Real("gain"); err != nil || r != x {
			t.Errorf("Real of %v: %v, %v", x, r, err)
		}
		if _, err := cfg.Int("gain"); err == nil {
			t.Errorf("%v was read as an integer", x)
		}
		cfg.Close()
	}
}

// A C text ends at its first NUL: such a string is refused, not cut.
func TestNulRefused(t *testing.T) {
	for name, b := range map[string]*Builder{
		"default": New().DefineText("title", "abc\x00def"),
		"value":   New().Memory("m", RankOverride, map[string]any{"title": "abc\x00def"}),
		"key":     New().Memory("m", RankOverride, map[string]any{"title\x00x": "abc"}),
		"argv":    App("app", []string{"app", "--title=abc\x00def"}),
	} {
		cfg, err := b.Create()
		var e *Error
		if !errors.As(err, &e) || e.Name != "argument" {
			t.Errorf("%s: %v", name, err)
		}
		if cfg != nil {
			cfg.Close()
		}
	}
	cfg, err := New().DefineText("title", "abc").Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if s, err := cfg.Text("title\x00x"); err == nil {
		t.Errorf("a key with a NUL read %q", s)
	}
}

func TestSchema(t *testing.T) {
	cfg, err := New().Schema(schemaText, "s.json").Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if v, err := cfg.Int("server.port"); err != nil || v != 8080 {
		t.Fatalf("server.port = %d, %v", v, err)
	}
	_, err = New().Schema(schemaText, "s.json").
		Memory("m", RankUserFile, map[string]any{"server.port": 70000}).Create()
	if e := refusal(t, err); e.Key != "server.port" {
		t.Fatalf("got %+v", e)
	}
	path := filepath.Join(t.TempDir(), "s.schema.json")
	if err := os.WriteFile(path, []byte(schemaText), 0o600); err != nil {
		t.Fatal(err)
	}
	cfg2, err := New().SchemaFile(path).Create()
	if err != nil {
		t.Fatal(err)
	}
	cfg2.Close()
}

func TestExplain(t *testing.T) {
	cfg, err := port().Memory("override", RankUserFile, map[string]any{"server.port": 9090}).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	text, err := cfg.Explain("server.port")
	if err != nil || !strings.Contains(text, "override") || !strings.Contains(text, "9090") {
		t.Fatalf("explain %q, %v", text, err)
	}
}

func TestClosed(t *testing.T) {
	cfg, err := port().Create()
	if err != nil {
		t.Fatal(err)
	}
	cfg.Close()
	if _, err := cfg.Int("server.port"); !errors.Is(err, ErrClosed) {
		t.Fatalf("after Close: %v", err)
	}
	if _, err := cfg.Explain("server.port"); !errors.Is(err, ErrClosed) {
		t.Fatalf("explain after Close: %v", err)
	}
	cfg.Close() // a second Close does nothing
}

func TestBuilderOnce(t *testing.T) {
	b := port()
	cfg, err := b.Create()
	if err != nil {
		t.Fatal(err)
	}
	cfg.Close()
	if _, err := b.Create(); err == nil {
		t.Fatal("a builder is created once")
	}
}

func TestEnvironmentSnapshot(t *testing.T) {
	t.Setenv("CFGO_TEST_ENV_SERVER__PORT", "9090")
	t.Setenv("CFGO_TEST_ENV_SERVER__TITLE", "çağrı=é")
	b := port().DefineText("server.title", "default").Env("goenv", RankEnv, "CFGO_TEST_ENV_")
	defer b.Close()
	t.Setenv("CFGO_TEST_ENV_SERVER__PORT", "9091")
	cfg, err := b.Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if v, err := cfg.Int("server.port"); err != nil || v != 9090 {
		t.Fatalf("server.port = %d, %v", v, err)
	}
	if v, err := cfg.Text("server.title"); err != nil || v != "çağrı=é" {
		t.Fatalf("server.title = %q, %v", v, err)
	}
}

func TestEnvName(t *testing.T) {
	t.Setenv("CFGO_TEST_CHOSEN_PORT", "9092")
	cfg, err := port().EnvName("server.port", "CFGO_TEST_CHOSEN_PORT").
		Env("goenv", RankEnv, "CFGO_TEST_ENV_").Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if v, err := cfg.Int("server.port"); err != nil || v != 9092 {
		t.Fatalf("server.port = %d, %v", v, err)
	}
	if _, err := port().EnvName("server.prot", "PORT").Create(); err == nil {
		t.Fatal("a variable for a key that is not defined was accepted")
	}
}

func TestBuilderClose(t *testing.T) {
	b := port().Cli("cli", RankCli, []string{"test", "--server.port=8081"})
	b.Close()
	b.Close()
	if b.b != nil || len(b.keep) != 0 {
		t.Fatal("closed builder retains C-owned resources")
	}
	if _, err := b.Create(); err == nil {
		t.Fatal("a closed builder was accepted")
	}
}

func TestApp(t *testing.T) {
	t.Setenv("GOAPP_SERVER__NAME", "from env")
	cfg, err := App("goapp", []string{"goapp", "--server.port=7070", "--server.title=çağrı"}).
		DefineInt("server.port", 8080, 1, 65535).DefineText("server.title", "default").
		DefineText("server.name", "default").Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if v, err := cfg.Int("server.port"); err != nil || v != 7070 {
		t.Fatalf("server.port = %d, %v", v, err)
	}
	if v, err := cfg.Text("server.title"); err != nil || v != "çağrı" {
		t.Fatalf("server.title = %q, %v", v, err)
	}
	if v, err := cfg.Text("server.name"); err != nil || v != "from env" {
		t.Fatalf("server.name = %q, %v", v, err)
	}
}

// Reads from many goroutines while one closes: -race checks the guard.
func TestConcurrent(t *testing.T) {
	cfg, err := port().Create()
	if err != nil {
		t.Fatal(err)
	}
	var wg sync.WaitGroup
	for i := 0; i < 8; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for j := 0; j < 200; j++ {
				if _, err := cfg.Int("server.port"); err != nil && !errors.Is(err, ErrClosed) {
					t.Error(err)
					return
				}
			}
		}()
	}
	cfg.Close()
	wg.Wait()
}

func TestFilePart(t *testing.T) {
	path := filepath.Join(t.TempDir(), "f.toml")
	if err := os.WriteFile(path, []byte("[tool.Other]\nA = 1\n[tool.app]\nsize = 9\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	cfg, err := New().FilePart("f", RankUserFile, path, "tool.app", "cache").
		FilePart("g", RankUserFile, path, "tool.none", "", Optional).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if n, err := cfg.Int("cache.size"); err != nil || n != 9 {
		t.Fatal(n, err)
	}
	if _, err := New().FilePart("f", RankUserFile, path, "tool.app.size", "").Create(); err == nil {
		t.Fatal("a value is no part")
	}
}

func TestFileRelative(t *testing.T) {
	type paths struct {
		Data string   `cf:",file-relative" default:"here"`
		More []string `cf:",file-relative" default:""`
		None string   `cf:",file-relative" default:"here"`
	}
	dir := t.TempDir()
	path := filepath.Join(dir, "f.toml")
	if err := os.WriteFile(path, []byte("data = \"x\"\nmore = [\"y\", \"/z\"]\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	var p paths
	cfg, err := New().DefineStruct(&p).File("f", RankUserFile, path).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if err := cfg.Fill(&p); err != nil {
		t.Fatal(err)
	}
	front := strings.TrimSuffix(path, "f.toml")
	if p.Data != front+"x" || len(p.More) != 2 || p.More[0] != front+"y" || p.More[1] != "/z" || p.None != "here" {
		t.Fatal(p)
	}
	type wrong struct {
		N int `cf:",file-relative" default:"1"`
	}
	if _, err := New().DefineStruct(&wrong{}).Create(); err == nil {
		t.Fatal("a number is no path")
	}
}

func TestCommandLine(t *testing.T) {
	type job struct {
		Source  string   `cf:",argument"`
		Verbose int      `cf:",alias=v,counted" default:"0"`
		Port    int      `cf:",alias=p,alias=listen" default:"80"`
		Files   []string `cf:",argument" default:""`
	}
	var j job
	if err := LoadFrom(&j, New().Cli("cli", RankCli, []string{"prog", "a", "-vvp8080", "b", "c", "-v"})); err != nil {
		t.Fatal(err)
	}
	if j.Source != "a" || j.Verbose != 3 || j.Port != 8080 || len(j.Files) != 2 || j.Files[1] != "c" {
		t.Fatal(j)
	}
	if err := LoadFrom(&job{}, New().Cli("cli", RankCli, []string{"prog"})); err == nil {
		t.Fatal("an argument that is not there")
	}
	type one struct {
		N    int    `cf:",alias=n" default:"0"`
		Text string `cf:",argument" default:""`
	}
	if err := LoadFrom(&one{}, New().Cli("cli", RankCli, []string{"prog", "x", "y"})); err == nil {
		t.Fatal("an argument too many")
	}
}

func TestNullIsAbsent(t *testing.T) {
	type table struct{ N int }
	type spare struct {
		N    int
		Port *int
		Host string  `cf:",optional"`
		List []table `cf:",optional"`
	}
	path := filepath.Join(t.TempDir(), "a.json")
	load := func(text string) (*Config, error) {
		if err := os.WriteFile(path, []byte(text), 0o600); err != nil {
			t.Fatal(err)
		}
		return New().File("f", RankUserFile, path).DefineStruct(&spare{}).Create()
	}
	cfg, err := load(`{"n": 1, "port": null, "host": null, "list": null}`)
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	var got spare
	if err := cfg.Fill(&got); err != nil {
		t.Fatal(err)
	}
	if got.N != 1 || got.Port != nil || got.Host != "" || got.List != nil {
		t.Fatalf("%+v", got)
	}
	if _, err := load(`{"n": null}`); err == nil || !strings.Contains(err.Error(), "null where int") {
		t.Fatal(err)
	}
}

func TestUsage(t *testing.T) {
	type inner struct {
		Port int `default:"80"`
	}
	type outer struct {
		Tls inner `doc:"The certificate"`
	}
	type tool struct {
		Server inner            `doc:"Where it listens"`
		Peers  map[string]outer `doc:"Each by its name"`
		List   []outer          `cf:",optional" doc:"In turn"`
		Dump   bool             `cf:",hidden" default:"false"`
	}
	cfg, err := New().DefineStruct(&tool{}).Create()
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	text, err := cfg.Usage("tool", "TOOL_")
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{"Usage: tool [options]\n", "\n[server] Where it listens\n  --server.port <int>\n",
		"env TOOL_SERVER_PORT", "\n[list.<n>.tls] The certificate\n"} {
		if !strings.Contains(text, want) {
			t.Fatalf("no %q in %s", want, text)
		}
	}
	if strings.Contains(text, "dump") {
		t.Fatal(text)
	}
	two, err := New().DefineInt("a.n", 1, 0, 9).Describe("a", "One").Create()
	if err != nil {
		t.Fatal(err)
	}
	defer two.Close()
	if text, _ = two.Usage("t", ""); text != "Usage: t [options]\n\n[a] One\n  --a.n <int>\n        default 1; range 0..9\n" {
		t.Fatal(text)
	}
}

func TestCommands(t *testing.T) {
	type tool struct {
		Command string `cf:",oneof=serve|build,command"`
		Verbose bool   `default:"false"`
	}
	type serve struct {
		Root string `cf:",argument"`
		Port int    `cf:",alias=p" default:"80"`
	}
	type build struct {
		Path string `cf:",alias=p" default:"out"`
	}
	var top tool
	var s serve
	var b build
	open := func(args ...string) (*Config, error) {
		return New().DefineStruct(&top).DefineStructUnder("serve", &s).DefineStructUnder("build", &b).
			Cli("cli", RankCli, append([]string{"prog"}, args...)).Create()
	}
	cfg, err := open("serve", "-p", "81", "www")
	if err != nil {
		t.Fatal(err)
	}
	defer cfg.Close()
	if err = cfg.Fill(&top); err != nil || top.Command != "serve" {
		t.Fatal(top, err)
	}
	if err = cfg.FillUnder("serve", &s); err != nil || s.Port != 81 || s.Root != "www" {
		t.Fatal(s, err)
	}
	other, err := open("build", "-p", "x")
	if err != nil {
		t.Fatal(err)
	}
	defer other.Close()
	if err = other.FillUnder("build", &b); err != nil || b.Path != "x" {
		t.Fatal(b, err)
	}
	s = serve{} // what a struct holds is its default
	if c, err := open("serve"); err == nil {
		c.Close()
		t.Fatal("serve without its argument")
	}
}

func TestMissingIsError(t *testing.T) {
	_, err := New().DefineInt("server.port", 8080, 1, 65535).MissingIsError("server.port").Create()
	if err == nil || !strings.Contains(err.Error(), "server.port") {
		t.Errorf("%v", err)
	}
	cfg, err := New().DefineInt("server.port", 8080, 1, 65535).MissingIsError("").Create()
	if err != nil {
		t.Fatal(err)
	}
	cfg.Close()
}
