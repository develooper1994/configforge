// The contract of lists.schema.json, in Rust: written by `configforge
// gen --schema --lang rust`. Regenerate it from the schema rather
// than editing it.

use configforge::{Builder, Key};

/// The schema, the contract's one source: [`contract`] gives it to a
/// builder, which reads it as it would read the file.
pub const SCHEMA: &str = "{
  \"type\": \"object\",
  \"additionalProperties\": false,
  \"properties\": {
    \"tags\": {\"type\": \"array\", \"items\": {\"type\": \"string\"}, \"default\": [\"a\", \"b\\\"c\"]},
    \"list\": {\"type\": \"boolean\", \"default\": true},
    \"ports\": {\"type\": \"array\", \"items\": {\"type\": \"integer\"}},
    \"key\": {
      \"type\": \"array\",
      \"items\": {\"type\": \"object\", \"properties\": {\"type\": {\"type\": \"string\", \"default\": \"rsa\"}}}
    },
    \"srv\": {
      \"type\": \"object\",
      \"properties\": {
        \"name\": {\"type\": \"string\", \"default\": \"s\"},
        \"up\": {
          \"type\": \"array\",
          \"items\": {
            \"type\": \"object\",
            \"required\": [\"host\"],
            \"properties\": {
              \"weight\": {\"type\": \"number\", \"default\": 0.1},
              \"host\": {\"type\": \"string\"},
              \"note\": {\"type\": \"string\"},
              \"token\": {\"type\": \"string\", \"writeOnly\": true},
              \"class\": {\"type\": \"integer\", \"default\": 1},
              \"max-conn\": {\"type\": \"integer\", \"default\": 5},
              \"tags\": {\"type\": \"array\", \"items\": {\"type\": \"string\"}, \"default\": [\"x\"]},
              \"tls\": {
                \"type\": \"object\",
                \"properties\": {\"on\": {\"type\": \"boolean\", \"default\": true}, \"cert\": {\"type\": \"string\"}}
              },
              \"path\": {
                \"type\": \"array\",
                \"items\": {\"type\": \"object\", \"properties\": {\"name\": {\"type\": \"string\", \"default\": \"/\"}}}
              }
            }
          }
        },
        \"a\": {
          \"type\": \"object\",
          \"properties\": {\"deep\": {\"type\": \"array\", \"items\": {\"type\": \"integer\"}}}
        }
      }
    }
  }
}
";

/// Every definition the schema makes, on `b`.
pub fn contract(b: Builder) -> Builder {
    b.schema(SCHEMA, "lists.schema.json")
}

// tags: a list; its elements are tags.0, tags.1, ... and tags.count
pub const LIST: Key<bool> = Key::new("list", true);
// ports: a list; its elements are ports.0, ports.1, ... and ports.count
// key.*.type: in each table of a list, whose number is the *
pub const SRV_NAME: Key<String> = Key::new("srv.name", "s");
// srv.up.*.weight: in each table of a list, whose number is the *
// srv.up.*.host: in each table of a list, whose number is the *
// srv.up.*.note: in each table of a list, whose number is the *
// srv.up.*.token: in each table of a list, whose number is the *
// srv.up.*.class: in each table of a list, whose number is the *
// srv.up.*.max-conn: in each table of a list, whose number is the *
// srv.up.*.tags: in each table of a list, whose number is the *
// srv.up.*.tls.on: in each table of a list, whose number is the *
// srv.up.*.tls.cert: in each table of a list, whose number is the *
// srv.up.*.path.*.name: in each table of a list, whose number is the *
// srv.a.deep: a list; its elements are srv.a.deep.0, srv.a.deep.1, ... and srv.a.deep.count

// A table of `srv.up.*.path`.
configforge::settings! {
    pub struct SrvUpPath {
        pub name: String => "/",
    }
}

// A table of `srv.up.*.tls`.
configforge::settings! {
    pub struct SrvUpTls {
        pub on: bool => true,
        pub cert: Option<String>,
    }
}

// A table of `srv.up`.
configforge::settings! {
    pub struct SrvUp {
        pub weight: f64 => 0.1,
        pub host: String,
        pub note: Option<String>,
        pub token: Option<String>,
        pub class: i64 => 1,
        // srv.up.*.max-conn: its name is no field's; read it by its key
        pub tags: Vec<String> => vec!["x"],
        pub tls: SrvUpTls,
        pub path: Vec<SrvUpPath> => vec![],
    }
}

// A table of `key`.
configforge::settings! {
    pub struct KeyTable {
        pub r#type: String => "rsa",
    }
}

configforge::settings! {
    pub struct Settings {
        pub tags: Vec<String> = "tags" => vec!["a", "b\"c"],
        pub list: bool = "list" => true,
        pub ports: Vec<i64> = "ports" => vec![],
        pub key: Vec<KeyTable> = "key" => vec![],
        pub srv_name: String = "srv.name" => "s",
        pub srv_up: Vec<SrvUp> = "srv.up" => vec![],
        pub srv_a_deep: Vec<i64> = "srv.a.deep" => vec![],
    }
}
