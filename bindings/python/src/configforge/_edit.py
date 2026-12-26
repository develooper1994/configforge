"""Create, update and delete as one change (cf_edit.h).

    with cf.edit(cfg, "store", note="admin, 2026-10-30: incident 42") as e:
        e["pool.size"] = 32
        e["log.level"] = "debug"
        del e["feature.beta"]          # the next source down supplies it

    with cf.edit(cfg, "user") as e:
        e.put(settings)                # a dataclass: what of it changed

Leaving the block commits the whole change, or raises :class:`Error`
and writes nothing; an exception inside the block drops it. Or by hand:
``e = cf.edit(cfg, "store"); e.set(...); e.commit(note)``. Under a
:class:`Live`, ``live.commit(e, note)`` commits and reloads.
"""

from __future__ import annotations

import ctypes
from typing import Any

from . import _native as n
from ._config import Config, Error
from ._settings import flat


class Edit:
    """A change gathered before anything is written. Commit once."""

    def __init__(self, cfg: Config, target: str, note: str | None = None):
        e = n.new_error()
        self._e = n.lib.cf_edit_begin(cfg._c, n.text(target), ctypes.byref(e))
        if not self._e:
            raise Error._from(e)
        self._note = note
        self._cfg = cfg  # what it was built from may still point into its texts

    def _live(self) -> int:
        if not self._e:
            raise RuntimeError("this edit was already committed or dropped")
        return self._e

    def set(self, key: str, value: Any) -> Edit:
        """Set ``key``: a bool, int, float or str - text is typed by the
        contract as a file's is."""
        k = n.text(key)
        if isinstance(value, bool):
            n.lib.cf_edit_set_bool(self._live(), k, int(value))
        elif isinstance(value, int):
            n.lib.cf_edit_set_int(self._live(), k, value)
        elif isinstance(value, float):
            if not n.HAVE_REAL:
                raise RuntimeError("this libconfigforge was built without reals")
            n.lib.cf_edit_set_real(self._live(), k, value)
        elif isinstance(value, str):
            n.lib.cf_edit_set_text(self._live(), k, n.text(value))
        else:
            raise TypeError(f"a setting is bool, int, float or str, not {type(value)!r}")
        return self

    def unset(self, key: str) -> Edit:
        """Delete ``key`` from the target, so the next source down supplies it."""
        n.lib.cf_edit_unset(self._live(), n.text(key))
        return self

    def put(self, settings: Any, *, under: str = "") -> Edit:
        """The dataclass ``settings`` written back (2.9): every field whose value
        is not as the configuration has it; ``under`` is as ``define`` had it. A
        list goes whole, None unsets its key, and a map loses the names that it
        no longer has. A field that did not change keeps the source it has."""
        if not n.HAVE_CHANGES:
            raise RuntimeError("Edit.put needs libconfigforge 2.9 (cf_edit_changes)")
        first = len(self)
        for key, value in flat(settings, under):
            if value is None:
                self.unset(key)
            else:
                self.set(key, value)
        n.lib.cf_edit_changes(self._live(), first)
        return self

    def changes(self, first: int = 0) -> Edit:
        """Only what changes (2.9): what the configuration already says, of the keys
        after the first ``first``, goes out of the edit again. A list needs its
        length, ``ports.count``, beside its elements."""
        if not n.HAVE_CHANGES:
            raise RuntimeError("Edit.changes needs libconfigforge 2.9 (cf_edit_changes)")
        n.lib.cf_edit_changes(self._live(), first)
        return self

    __setitem__ = set

    def __delitem__(self, key: str) -> None:
        self.unset(key)

    def __len__(self) -> int:
        return n.lib.cf_edit_count(self._e) if self._e else 0

    def commit(self, note: str | None = None) -> None:
        """Check and write the whole change, or raise :class:`Error`,
        writing nothing. Spends the edit."""
        e = n.new_error()
        why = n.encode(note if note is not None else self._note)  # may raise: the edit stays
        raw, self._e = self._live(), None
        if not n.lib.cf_edit_commit(raw, why, ctypes.byref(e)):
            raise Error._from(e)

    def abort(self) -> None:
        """Drop the edit; nothing is written."""
        if self._e:
            n.lib.cf_edit_abort(self._e)
            self._e = None

    def __enter__(self) -> Edit:  # noqa: PYI034 - typing.Self is 3.11
        return self

    def __exit__(self, kind, value, tb) -> None:
        if kind is None:
            self.commit()
        else:
            self.abort()

    def __del__(self) -> None:
        self.abort()


def edit(cfg: Config, target: str, note: str | None = None) -> Edit:
    """An :class:`Edit` of ``target``, a writable source of ``cfg``."""
    return Edit(cfg, target, note)
