// The contract of maps.schema.json, in Rust: written by `configforge
// gen --schema --lang rust`. Regenerate it from the schema rather
// than editing it.

use configforge::{Builder, Key};

/// The schema, the contract's one source: [`contract`] gives it to a
/// builder, which reads it as it would read the file.
pub const SCHEMA: &str = "{
  \"$schema\": \"https://json-schema.org/draft/2020-12/schema\",
  \"type\": \"object\",
  \"properties\": {
    \"name\": {
      \"type\": \"string\",
      \"default\": \"app\"
    },
    \"app\": {
      \"type\": \"object\",
      \"properties\": {
        \"labels\": {
          \"type\": \"object\",
          \"additionalProperties\": {
            \"type\": \"integer\"
          }
        },
        \"n\": {
          \"type\": \"integer\",
          \"default\": 1
        }
      }
    },
    \"server\": {
      \"type\": \"object\",
      \"additionalProperties\": {
        \"type\": \"object\",
        \"required\": [
          \"host\"
        ],
        \"properties\": {
          \"host\": {
            \"type\": \"string\",
            \"description\": \"Where it listens.\"
          },
          \"port\": {
            \"type\": \"integer\",
            \"default\": 80
          },
          \"tls\": {
            \"type\": \"object\",
            \"properties\": {
              \"cert\": {
                \"type\": \"string\"
              }
            }
          },
          \"env\": {
            \"type\": \"object\",
            \"x-name\": \"variable\",
            \"additionalProperties\": {
              \"type\": \"string\"
            }
          },
          \"up\": {
            \"type\": \"array\",
            \"items\": {
              \"type\": \"object\",
              \"properties\": {
                \"weight\": {
                  \"type\": \"integer\",
                  \"default\": 1
                }
              }
            }
          }
        }
      }
    },
    \"pool\": {
      \"type\": \"array\",
      \"items\": {
        \"type\": \"object\",
        \"properties\": {
          \"size\": {
            \"type\": \"integer\",
            \"default\": 3
          },
          \"limit\": {
            \"type\": \"object\",
            \"additionalProperties\": {
              \"type\": \"object\",
              \"properties\": {
                \"max\": {
                  \"type\": \"integer\",
                  \"default\": 4
                }
              }
            }
          }
        }
      }
    }
  }
}
";

/// Every definition the schema makes, on `b`.
pub fn contract(b: Builder) -> Builder {
    b.schema(SCHEMA, "maps.schema.json")
}

pub const NAME: Key<String> = Key::new("name", "app");
// app.labels.<name>: under a name that the user picks; Settings has it
pub const APP_N: Key<i64> = Key::new("app.n", 1);
// server.<name>.host: under a name that the user picks; Settings has it
// server.<name>.port: under a name that the user picks; Settings has it
// server.<name>.tls.cert: under a name that the user picks; Settings has it
// server.<name>.env.<variable>: under a name that the user picks; Settings has it
// server.<name>.up.*.weight: under a name that the user picks; Settings has it
// pool.*.size: in each table of a list, whose number is the *
// pool.*.limit.<name>.max: under a name that the user picks; Settings has it

// A table of `pool.*.limit`.
configforge::settings! {
    pub struct PoolLimit {
        pub max: i64 => 4,
    }
}

// A table of `pool`.
configforge::settings! {
    pub struct Pool {
        pub size: i64 => 3,
        pub limit: std::collections::BTreeMap<String, PoolLimit>,
    }
}

// A table of `server.<name>.up`.
configforge::settings! {
    pub struct ServerUp {
        pub weight: i64 => 1,
    }
}

// A table of `server.<name>.tls`.
configforge::settings! {
    pub struct ServerTls {
        pub cert: Option<String>,
    }
}

// A table of `server`.
configforge::settings! {
    pub struct Server {
        pub host: String,
        pub port: i64 => 80,
        pub tls: ServerTls,
        pub env: std::collections::BTreeMap<String, String>,
        pub up: Vec<ServerUp> => vec![],
    }
}

configforge::settings! {
    pub struct Settings {
        pub name: String = "name" => "app",
        pub app_labels: std::collections::BTreeMap<String, i64> = "app.labels",
        pub app_n: i64 = "app.n" => 1,
        pub server: std::collections::BTreeMap<String, Server> = "server",
        pub pool: Vec<Pool> = "pool" => vec![],
    }
}
