package configforge_test

import (
	"fmt"
	"log"
	"time"

	configforge "github.com/develooper1994/configforge/bindings/go"
)

type Settings struct {
	Token    string        `cf:",secret"` // no default: required
	Server   Server        // a section: server.port
	LogLevel string        `cf:",oneof=debug|info|warn" default:"info"`
	Timeout  time.Duration `cf:",max=1h" default:"30s"`
	Workers  *int          `cf:",min=1,max=64"` // nil when unset
}

type Server struct {
	Host string `default:"0.0.0.0"`
	Port uint16 `cf:",min=1" default:"8080" doc:"where to listen"`
}

// LoadFrom takes the sources; Load(&s, "myapp") reads the command line and
// the environment.
func ExampleLoadFrom() {
	var s Settings
	b := configforge.New().Memory("file", configforge.RankUserFile,
		map[string]any{"token": "x", "server.port": 9000, "timeout": "2m"})
	if err := configforge.LoadFrom(&s, b); err != nil {
		log.Fatal(err)
	}
	fmt.Println(s.Server.Host, s.Server.Port, s.LogLevel, s.Timeout, s.Workers)
	// Output: 0.0.0.0 9000 info 2m0s <nil>
}

func ExampleGet() {
	cfg, err := configforge.New().DefineInt("server.port", 8080, 1, 65535).Create()
	if err != nil {
		log.Fatal(err)
	}
	defer cfg.Close()
	port, err := configforge.Get[uint16](cfg, "server.port")
	fmt.Println(port, err, configforge.GetOr(cfg, "server.host", "localhost"))
	// Output: 8080 <nil> localhost
}
