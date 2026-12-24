//! A configuration as a serde data format (the feature `serde`, D-256): it
//! reads the values a contract let through and never defines one.

use crate::{Config, Error};
use serde::de::value::StrDeserializer;
use serde::de::{self, DeserializeOwned, DeserializeSeed, Error as _, IntoDeserializer, Visitor};
use std::fmt;

/// What a visitor refused, and the key it was at.
#[derive(Debug)]
struct Refused {
    key: Option<String>,
    why: String,
}

impl fmt::Display for Refused {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.why)
    }
}

impl std::error::Error for Refused {}

impl de::Error for Refused {
    fn custom<T: fmt::Display>(why: T) -> Refused {
        Refused {
            key: None,
            why: why.to_string(),
        }
    }
}

impl Refused {
    /// The innermost key is the one refused.
    fn at(mut self, key: &str) -> Refused {
        self.key.get_or_insert_with(|| key.to_string());
        self
    }
}

impl Config {
    /// The whole configuration as any type serde can fill, its keys the
    /// fields' names (the feature `serde`). The contract is not made from
    /// the type: define it, or read a schema; without one, a value is what
    /// its source says it is, and a variable's text is a text.
    ///
    /// The error of a value the type does not take has its key and place.
    pub fn deserialize<T: DeserializeOwned>(&self) -> Result<T, Error> {
        self.deserialize_at("")
    }

    /// [`deserialize`](Config::deserialize) for the table, the list or the
    /// value at `key`.
    pub fn deserialize_at<T: DeserializeOwned>(&self, key: &str) -> Result<T, Error> {
        T::deserialize(At {
            cfg: self,
            key: key.to_string(),
        })
        .map_err(|e| {
            let key = e.key.unwrap_or_else(|| key.to_string());
            crate::settings::refused(self, &key, 0, &e.why)
        })
    }
}

/// What is at a key: a value, a list or a table.
struct At<'a> {
    cfg: &'a Config,
    key: String,
}

impl At<'_> {
    fn below(&self, name: &str) -> String {
        if self.key.is_empty() {
            name.to_string()
        } else {
            format!("{}.{name}", self.key)
        }
    }

    fn count(&self) -> Option<usize> {
        (!self.key.is_empty())
            .then(|| self.cfg.get(&format!("{}.count", self.key)))
            .flatten()
            // A table may have a member of that name.
            .filter(|n: &usize| *n == 0 || self.cfg.is_there(&format!("{}.0", self.key)))
    }

    fn visit<'de, V: Visitor<'de>>(&self, visitor: V) -> Result<V::Value, Refused> {
        let (cfg, key) = (self.cfg, self.key.as_str());

        if cfg.has(key) {
            if let Some(v) = cfg.get::<bool>(key) {
                visitor.visit_bool(v)
            } else if let Some(v) = cfg.get::<i64>(key) {
                visitor.visit_i64(v)
            } else if let Some(v) = cfg.get::<f64>(key) {
                visitor.visit_f64(v)
            } else if let Some(v) = cfg.str(key) {
                visitor.visit_str(v)
            } else {
                visitor.visit_unit() // a null
            }
        } else if let Some(count) = self.count() {
            visitor.visit_seq(Items {
                at: self,
                next: 0,
                count,
            })
        } else {
            visitor.visit_map(Members {
                at: self,
                names: cfg.children(key).into_iter(),
                value: None,
            })
        }
    }
}

impl<'de> de::Deserializer<'de> for At<'_> {
    type Error = Refused;

    fn deserialize_any<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Refused> {
        self.visit(visitor).map_err(|e| e.at(&self.key))
    }

    /// A key that is there has a value; one that is not is no field at all.
    fn deserialize_option<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Refused> {
        if self.cfg.is_null(&self.key) {
            return visitor.visit_none();
        }
        visitor.visit_some(self)
    }

    fn deserialize_newtype_struct<V: Visitor<'de>>(
        self,
        _: &'static str,
        visitor: V,
    ) -> Result<V::Value, Refused> {
        visitor.visit_newtype_struct(self)
    }

    /// A variant's name, or a table of one member named after it.
    fn deserialize_enum<V: Visitor<'de>>(
        self,
        _: &'static str,
        _: &'static [&'static str],
        visitor: V,
    ) -> Result<V::Value, Refused> {
        let key = self.key.clone();
        let read = match self.cfg.str(&self.key) {
            Some(name) => {
                let name: StrDeserializer<Refused> = name.into_deserializer();
                visitor.visit_enum(name)
            }
            None => match self.cfg.children(&self.key).as_slice() {
                [name] => visitor.visit_enum(Variant {
                    key: self.below(name),
                    name: name.clone(),
                    cfg: self.cfg,
                }),
                _ => Err(Refused::custom(
                    "neither a variant's name nor a table of one variant",
                )),
            },
        };
        read.map_err(|e| e.at(&key))
    }

    serde::forward_to_deserialize_any! {
        bool i8 i16 i32 i64 i128 u8 u16 u32 u64 u128 f32 f64 char str string
        bytes byte_buf unit unit_struct seq tuple tuple_struct map struct
        identifier ignored_any
    }
}

struct Items<'a> {
    at: &'a At<'a>,
    next: usize,
    count: usize,
}

impl<'de> de::SeqAccess<'de> for Items<'_> {
    type Error = Refused;

    fn next_element_seed<T: DeserializeSeed<'de>>(
        &mut self,
        seed: T,
    ) -> Result<Option<T::Value>, Refused> {
        if self.next == self.count {
            return Ok(None);
        }
        let key = self.at.below(&self.next.to_string());
        self.next += 1;
        seed.deserialize(At {
            cfg: self.at.cfg,
            key,
        })
        .map(Some)
    }

    fn size_hint(&self) -> Option<usize> {
        // Of a document's word for it, no more than is worth trusting.
        Some((self.count - self.next).min(4096))
    }
}

struct Members<'a> {
    at: &'a At<'a>,
    names: std::vec::IntoIter<String>,
    value: Option<String>,
}

impl<'de> de::MapAccess<'de> for Members<'_> {
    type Error = Refused;

    fn next_key_seed<K: DeserializeSeed<'de>>(
        &mut self,
        seed: K,
    ) -> Result<Option<K::Value>, Refused> {
        let Some(name) = self.names.next() else {
            return Ok(None);
        };
        let key = self.at.below(&name);
        let read = seed.deserialize(IntoDeserializer::<Refused>::into_deserializer(
            name.as_str(),
        ));
        self.value = Some(key.clone());
        read.map(Some).map_err(|e| e.at(&key))
    }

    fn next_value_seed<V: DeserializeSeed<'de>>(&mut self, seed: V) -> Result<V::Value, Refused> {
        let key = self.value.take().unwrap_or_default();
        seed.deserialize(At {
            cfg: self.at.cfg,
            key,
        })
    }
}

struct Variant<'a> {
    cfg: &'a Config,
    key: String,
    name: String,
}

impl<'de, 'a> de::EnumAccess<'de> for Variant<'a> {
    type Error = Refused;
    type Variant = At<'a>;

    fn variant_seed<V: DeserializeSeed<'de>>(self, seed: V) -> Result<(V::Value, At<'a>), Refused> {
        let name: StrDeserializer<Refused> = self.name.as_str().into_deserializer();
        let read = seed.deserialize(name)?;
        Ok((
            read,
            At {
                cfg: self.cfg,
                key: self.key,
            },
        ))
    }
}

impl<'de> de::VariantAccess<'de> for At<'_> {
    type Error = Refused;

    fn unit_variant(self) -> Result<(), Refused> {
        Err(Refused::custom("a variant that holds nothing, written with a value").at(&self.key))
    }
    fn newtype_variant_seed<T: DeserializeSeed<'de>>(self, seed: T) -> Result<T::Value, Refused> {
        seed.deserialize(self)
    }
    fn tuple_variant<V: Visitor<'de>>(self, _: usize, visitor: V) -> Result<V::Value, Refused> {
        de::Deserializer::deserialize_any(self, visitor)
    }
    fn struct_variant<V: Visitor<'de>>(
        self,
        _: &'static [&'static str],
        visitor: V,
    ) -> Result<V::Value, Refused> {
        de::Deserializer::deserialize_any(self, visitor)
    }
}

impl Config {
    /// Whether anything is at `key`: a value, or a table or list under it.
    fn is_there(&self, key: &str) -> bool {
        self.has(key) || !self.children(key).is_empty()
    }

    fn is_null(&self, key: &str) -> bool {
        self.has(key)
            && self.get::<bool>(key).is_none()
            && self.get::<i64>(key).is_none()
            && self.get::<f64>(key).is_none()
            && self.str(key).is_none()
    }
}

#[cfg(test)]
mod tests {
    use crate::{flag, rank, Builder, Def};
    use serde::Deserialize;
    use std::collections::BTreeMap;

    #[derive(Debug, Deserialize, PartialEq)]
    #[serde(rename_all = "lowercase")]
    enum Store {
        Memory,
        File { path: String },
        Pool(Vec<u8>),
    }

    #[derive(Debug, Deserialize)]
    struct App {
        name: String,
        port: u16,
        ratio: f32,
        debug: Option<bool>,
        #[serde(default)]
        workers: Option<u32>,
        upstream: Vec<Upstream>,
        labels: BTreeMap<String, String>,
        store: Store,
        other: Store,
        pool: Store,
    }

    #[derive(Debug, Deserialize, PartialEq)]
    struct Upstream {
        host: String,
        count: Option<u8>,
    }

    const DOC: &str = r#"{"name": "x", "port": 8080, "ratio": 0.5, "debug": true,
        "upstream": [{"host": "a", "count": 2}, {"host": "b"}],
        "labels": {"count": "one", "b": "two"},
        "store": "memory", "other": {"file": {"path": "/x"}},
        "pool": {"pool": [1, 2]}}"#;

    fn file(name: &str, text: &str) -> Builder {
        let path = std::env::temp_dir().join(format!("cf_de_{}_{name}", std::process::id()));
        std::fs::write(&path, text).unwrap();
        Builder::new().file("f", rank::USER_FILE, path.to_str().unwrap(), 0, None)
    }

    #[test]
    fn names_are_made_into_keys() {
        let path = std::env::temp_dir().join(format!("cf_fold_{}.json", std::process::id()));
        std::fs::write(&path, r#"{"creation date": "a"}"#).unwrap();
        let cfg = Builder::new()
            .file(
                "f",
                rank::USER_FILE,
                path.to_str().unwrap(),
                crate::FOLD_NAMES,
                None,
            )
            .create()
            .unwrap();
        assert_eq!(cfg.text("creation_date").unwrap(), "a");
        std::fs::remove_file(&path).unwrap();
    }

    #[test]
    fn a_document_is_any_type() {
        let cfg = file("a.json", DOC).create().unwrap();
        let app: App = cfg.deserialize().unwrap();
        assert_eq!((app.name.as_str(), app.port, app.ratio), ("x", 8080, 0.5));
        assert_eq!((app.debug, app.workers), (Some(true), None));
        assert_eq!(app.upstream.len(), 2);
        assert_eq!(
            (app.upstream[0].count, app.upstream[1].count),
            (Some(2), None)
        );
        assert_eq!(app.labels["count"], "one");
        assert_eq!(app.store, Store::Memory);
        assert_eq!(app.other, Store::File { path: "/x".into() });
        assert_eq!(app.pool, Store::Pool(vec![1, 2]));
        let one: Upstream = cfg.deserialize_at("upstream.1").unwrap();
        assert_eq!(one.host, "b");
        assert_eq!(cfg.deserialize_at::<u16>("port").unwrap(), 8080);
        let none = cfg
            .deserialize_at::<u16>("nosuch")
            .expect_err("no such key");
        assert_eq!(none.key, "nosuch");
    }

    #[test]
    fn a_refusal_has_its_key_and_place_and_no_secret() {
        #[derive(Debug, Deserialize)]
        #[allow(dead_code)]
        struct Bad {
            port: u16,
        }
        #[derive(Debug, Deserialize)]
        #[allow(dead_code)]
        struct Pin {
            pin: u16,
        }
        let cfg = file("b.json", "{\n \"port\": 70000, \"pin\": \"hunter2\"}")
            .define(Def::text("pin").flags(flag::SENSITIVE))
            .unknown(crate::Unknown::Ignore)
            .create()
            .unwrap();
        let e = cfg.deserialize::<Bad>().expect_err("a u16 cannot hold it");
        assert_eq!((e.key.as_str(), e.name.as_str()), ("port", "convert"));
        assert!(
            e.message.contains("b.json:2:") && e.message.contains("70000"),
            "{e}"
        );
        let e = cfg.deserialize::<Pin>().expect_err("a text is no number");
        assert!(e.key == "pin" && !e.message.contains("hunter2"), "{e}");
    }
}
