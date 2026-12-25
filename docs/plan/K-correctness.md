# K - correctness: the readers held to their standards

This group is for the evidence that a reader reads what its format says:
`.properties` against Java's own reader, the other libraries' known
weaknesses as tests, the readers proved under CBMC, differential fuzzing
against the libraries `bench/compare` already builds, the YAML, TOML and
INI limits made equal, one diagnostic model, the formats' table, and the
YAML reader's three differences from libyaml. Each card is read cold
against the tree before it opens (docs/Plan.md, "Read again after the
layout changes"); line numbers were read again against the tree at c16cae5 (2026-11-26).

Two Roadmap items are already done in part, with the evidence:

* "The YAML reader: no second document table" (item 5 of this group): the
  reader says the empty table only for a file with nothing in it
  (`lib/serialize/src/yaml.c:142`, `417`, `705`; N-4, f6c0ba7, which also
  took out the converter's and the pair test's workarounds). What is left
  is TOML's and INI's limits (K-5a, K-5b).
* "One diagnostic model" (item 6): `cf_reason_severity` and
  `cf_reason_weakness` exist (N-13, 2687154;
  `lib/base/include/configforge/cf_error.h:111-118`, tested in
  `lib/config/tests/test_reason.c`). What is left is the byte offset and
  the tools showing a reason (K-6a, K-6b).

Decisions used here: D-134 (K-1), D-135 (K-2), D-136 (K-3), D-137 (K-4);
K-5 amends the paragraph of D-109 that says "no one number is exact". The
choices these cards left open were decided on 2026-11-27; D-138
(K-6a and K-6b), D-139 (K-7a) and D-140 (K-8) are kept for them.

## D-223 - One error model (the maintainer, 2026-11-26, relayed from a side session: "I like the error model"; "the core uses the C89 standard")

It answers K-6a's and K-6b's questions and Y-28's choice C, and K-9c
follows it, so that `cf_error` changes shape once. K-6a, K-6b and Y-28
follow it; each carries it under "Organiser's answers". The core stays C89 (D-72): a newer standard's
feature is only a macro that is empty under C89.

1. **Errors cannot be ignored.** Every public function that returns a
   failure (a `cf_bool` or a status; a create, open, try or write) is
   marked `CF_NODISCARD` (`cf_port.h` defines it: `[[nodiscard]]` under
   C23 and C++17, empty under C89; GCC's `warn_unused_result` is not
   used). Today 16 of about 139 carry it: K-9c marks the rest, adds a
   gate that refuses an unmarked one, and CI's C23 build treats the
   warning as an error.
2. **`cf_error` carries** its code, its place (source, file, line,
   column, key), a reason text and a chain of causes ("could not read,
   because permission denied"). A sensitive key's value never enters the
   text. A plain C89 struct; the chain lives in the arena or a linked
   list.
3. **Every format and component returns the same `cf_error`.**
4. **Options with defaults (D-220):** by default the first error stops
   the work and is returned; an option collects every error (the
   compiler's case, Y-28); an option `cf_error_handler`, a function
   pointer, for logging or an embedded indicator.
5. **Held to:** the `CF_NODISCARD` gate; cppcheck and clang-tidy's
   `bugprone-unused-return-value` on the library itself; K-9b's injected
   faults also check that each failure returns the right code.
