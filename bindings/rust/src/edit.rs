//! Create, update and delete as one change (cf_edit.h).
//!
//! ```no_run
//! # let cfg = configforge::Builder::new().create().unwrap();
//! let mut e = configforge::Edit::begin(&cfg, "store").unwrap();
//! e.set("pool.size", 32).set("log.level", "debug").unset("feature.beta");
//! e.commit(Some("admin, 2026-10-30: incident 42")).unwrap();
//! ```
//!
//! An edit not committed is dropped, and nothing is written.

use crate::{c, new_error, nul_refusal, sys, Config, DefValue, Error, Keep, Settings};
use std::sync::{Arc, Mutex};

/// A value an edit sets: the contract types text as it types a file's.
#[derive(Clone, Debug, PartialEq)]
#[non_exhaustive]
pub enum EditValue {
    Bool(bool),
    Int(i64),
    Real(f64),
    Text(String),
}

macro_rules! from_int {
    ($($t:ty),*) => {$(
        impl From<$t> for EditValue {
            fn from(v: $t) -> EditValue {
                EditValue::Int(v as i64)
            }
        }
    )*};
}
from_int!(i8, i16, i32, i64, u8, u16, u32);

impl From<bool> for EditValue {
    fn from(v: bool) -> EditValue {
        EditValue::Bool(v)
    }
}
impl From<f64> for EditValue {
    fn from(v: f64) -> EditValue {
        EditValue::Real(v)
    }
}
impl From<&str> for EditValue {
    fn from(v: &str) -> EditValue {
        EditValue::Text(v.to_string())
    }
}
impl From<String> for EditValue {
    fn from(v: String) -> EditValue {
        EditValue::Text(v)
    }
}

/// A change to one writable source, gathered before anything is written.
pub struct Edit {
    e: *mut sys::cf_edit,
    /// The texts that the edit's snapshot may point into, which it outlives the
    /// [`Config`] with.
    _keep: (Arc<Keep>, Option<Arc<Mutex<Vec<Keep>>>>),
    /// The first key or text value set that held a NUL: not handed to the
    /// library, and the whole edit refused at commit, as a builder is at
    /// create - a value with a NUL is never written as a different one.
    nul: Option<Error>,
}

impl Edit {
    /// An edit of `target`, a source of `cfg` by name. Whether it can and
    /// may be written is asked at commit, with the rest.
    pub fn begin(cfg: &Config, target: &str) -> Result<Edit, Error> {
        let t = c(target);
        let mut e = new_error();
        let raw = unsafe { sys::cf_edit_begin(cfg.c, t.as_ptr(), &mut e) };
        if raw.is_null() {
            return Err(Error::from_raw(&e));
        }
        Ok(Edit {
            e: raw,
            _keep: (cfg._keep.clone(), cfg._shared.clone()),
            nul: None,
        })
    }

    /// Set `key`. A key set twice keeps the second. A key or a text value
    /// holding a NUL is not set, and the commit is refused with the error
    /// a builder gives for one.
    pub fn set<V: Into<EditValue>>(&mut self, key: &str, value: V) -> &mut Edit {
        let value = value.into();
        let refused = match (key.find('\0'), &value) {
            (Some(at), _) => Some(nul_refusal("a key", at)),
            (None, EditValue::Text(t)) => t.find('\0').map(|at| nul_refusal("a value", at)),
            (None, _) => None,
        };
        if let Some(err) = refused {
            if self.nul.is_none() {
                self.nul = Some(err);
            }
            return self;
        }
        let k = c(key);
        unsafe {
            match value {
                EditValue::Bool(b) => sys::cf_edit_set_bool(self.e, k.as_ptr(), b as sys::cf_bool),
                EditValue::Int(i) => sys::cf_edit_set_int(self.e, k.as_ptr(), i),
                EditValue::Real(r) => sys::cf_edit_set_real(self.e, k.as_ptr(), r),
                EditValue::Text(t) => {
                    let v = c(&t);
                    sys::cf_edit_set_text(self.e, k.as_ptr(), v.as_ptr())
                }
            };
        }
        self
    }

    /// Delete `key` from the target, so the next source down supplies it.
    pub fn unset(&mut self, key: &str) -> &mut Edit {
        let k = c(key);
        unsafe { sys::cf_edit_unset(self.e, k.as_ptr()) };
        self
    }

    /// The struct written back, one of [`settings!`](crate::settings): every field
    /// whose value is not as the configuration has it. A `Vec` goes whole, `None`
    /// unsets its key, and a map loses the names that it no longer has. A field that
    /// did not change keeps the source it has.
    ///
    /// ```no_run
    /// # configforge::settings! { struct Settings { port: u16 => 80, } }
    /// # let cfg = Settings::define(configforge::Builder::new()).create().unwrap();
    /// let mut s = Settings::read(&cfg);
    /// s.port = 9090;
    /// let mut e = configforge::Edit::begin(&cfg, "user").unwrap();
    /// e.put(&s);
    /// e.commit(None).unwrap();
    /// ```
    pub fn put<S: Settings>(&mut self, settings: &S) -> &mut Edit {
        self.put_in(settings, "")
    }

    /// [`put`](Edit::put) of what `define_under` defined.
    pub fn put_under<S: Settings>(&mut self, key: &str, settings: &S) -> &mut Edit {
        self.put_in(settings, &format!("{key}."))
    }

    fn put_in<S: Settings>(&mut self, settings: &S, prefix: &str) -> &mut Edit {
        let first = self.len();
        settings.put_in(self, prefix);
        self.changes(first)
    }

    /// Only what changes: what the configuration already says, of the keys after the
    /// first `first`, goes out of the edit again. A list needs its length,
    /// `ports.count`, beside its elements.
    pub fn changes(&mut self, first: usize) -> &mut Edit {
        unsafe { sys::cf_edit_changes(self.e, first) };
        self
    }

    /// A value of a field, or why there is none that can be written.
    pub(crate) fn stored(&mut self, key: &str, value: Result<DefValue, String>) {
        match value {
            Ok(DefValue::Bool(b)) => self.set(key, b),
            Ok(DefValue::Int(i)) => self.set(key, i),
            Ok(DefValue::Real(r)) => self.set(key, r),
            Ok(DefValue::Text(t)) => self.set(key, t),
            Err(why) => self.refuse(key, &why),
        };
    }

    pub(crate) fn refuse(&mut self, key: &str, why: &str) -> &mut Edit {
        if self.nul.is_none() {
            self.nul = Some(Error::of(
                sys::CF_E_CONVERT,
                key,
                "",
                format!("{key}: {why}"),
            ));
        }
        self
    }

    /// How many keys the edit changes.
    pub fn len(&self) -> usize {
        unsafe { sys::cf_edit_count(self.e) }
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    /// Check and write the whole change, `note` beside each value; or
    /// nothing, and the reason.
    pub fn commit(mut self, note: Option<&str>) -> Result<(), Error> {
        if let Some(refused) = self.nul.take() {
            return Err(refused); /* Drop aborts the edit */
        }
        let raw = std::mem::replace(&mut self.e, std::ptr::null_mut());
        let n = note.map(c);
        let mut e = new_error();
        let ok = unsafe {
            sys::cf_edit_commit(
                raw,
                n.as_ref().map_or(std::ptr::null(), |n| n.as_ptr()),
                &mut e,
            )
        };
        if ok == 0 {
            return Err(Error::from_raw(&e));
        }
        Ok(())
    }

    /// The handle, given up to a call that consumes it; or the refusal of
    /// a key or value with a NUL, the edit then aborted by Drop.
    pub(crate) fn into_raw(mut self) -> Result<*mut sys::cf_edit, Error> {
        if let Some(refused) = self.nul.take() {
            return Err(refused);
        }
        Ok(std::mem::replace(&mut self.e, std::ptr::null_mut()))
    }
}

impl Drop for Edit {
    fn drop(&mut self) {
        if !self.e.is_null() {
            unsafe { sys::cf_edit_abort(self.e) };
        }
    }
}

#[cfg(test)]
mod tests {
    use super::Edit;
    use crate::{rank, Builder};

    #[test]
    fn refused_at_commit_and_dropped_cleanly() {
        let cfg = Builder::new()
            .memory("mem", rank::USER_FILE, &[("a.b", "1")])
            .create()
            .unwrap();
        let mut e = Edit::begin(&cfg, "mem").unwrap();
        e.set("a.b", 2)
            .set("c.d", "x")
            .set("e.f", true)
            .unset("g.h");
        assert_eq!(e.len(), 4);
        let err = e.commit(Some("note")).unwrap_err();
        assert!(err.message.contains("cannot be written"), "{}", err.message);
        let mut dropped = Edit::begin(&cfg, "mem").unwrap();
        dropped.set("a.b", 3);
        drop(dropped); // nothing written, nothing leaked
    }

    #[test]
    fn a_value_with_a_nul_is_refused_not_changed() {
        let cfg = Builder::new()
            .memory("mem", rank::USER_FILE, &[("a.b", "1")])
            .create()
            .unwrap();
        let mut e = Edit::begin(&cfg, "mem").unwrap();
        e.set("a.b", "hunter\0two").set("c.d", "x");
        assert_eq!(e.len(), 1, "the value with a NUL was not handed over");
        let err = e.commit(None).unwrap_err();
        assert_eq!(err.code, crate::sys::CF_E_CONVERT);
        assert!(err.message.contains("a value"), "{}", err.message);
        assert!(err.message.contains("byte 6"), "{}", err.message);
        assert!(!err.message.contains("hunter"), "{}", err.message);

        let mut k = Edit::begin(&cfg, "mem").unwrap();
        k.set("a\0b", 1);
        let err = k.commit(None).unwrap_err();
        assert!(err.message.contains("a key"), "{}", err.message);
    }
}
