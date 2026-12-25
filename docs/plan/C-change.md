# C - for the people who change configuration

This group serves the people who change configuration and want to know, before
a merge or a deploy, what a change does: `configforge diff` that reads the
contract (arrays of arrays, durations and sizes compared as values, the keys
out of range or touching a secret), the durations and sizes a contract can
hold, the pull request's comment that says it, drift across many hosts, and the
help, completions and sample files a contract already has the facts for. Each
card is read cold against the tree, by someone who did not write it, before it
opens (docs/Plan.md, "Read again after the layout changes"); the line numbers
are those of `2395d65`. The Roadmap's item on Git's `textconv` driver has no
card: N-16 built it (see the report). Card ids follow the Roadmap items, so
there is no C-5. Versions (docs/Maintaining.md, "Versions"): C-2a, C-2b and C-1b are 1.10.0 (the row's "durations and sizes"; C-1b needs them); the other cards are in no row yet and ride the newest unreleased CHANGELOG heading when they land (today `## 1.9.0 — unreleased`; 1.8.0 is released, so nothing here is 1.8.0); every "CHANGELOG.md ... ### Added" below means that heading. Order of work: C-1a, C-2a, C-2b, C-1b, C-3a, C-3b, then the
rest in any order; the file lists the cards by Roadmap item.
