# Handoff

State of 2027-01-02, by Claude-Platform. Check each line against the tree and the
runs before you build on it. Delete this file in the commit that finishes its last
step (docs/Plan.md, "The loop").

## Where it stopped

2.18.0 is in `main` and `dev` (`26f38af2`); its tag `v2.18.0` on that commit is the
maintainer's. Everything up to 2.17.0 is published.

The next version is 2.19.0, without a new feature: card Y-90 gathers gains in speed
until they are worth an update (docs/Maintaining.md, "Versions"). The work is on
`claude/batch-19`.

## Left to do

1. After `v2.18.0` is published: the recipes (docs/Maintaining.md), bench.yml from
   `main`, `scripts/bench/page.py` and `scripts/bench/hard.py`.
2. The dependency updates: pull requests 418, 419 and 420.
3. Y-90.

## What to know first

- A cloud session's token may not push a tag nor delete a branch (403). GitHub
  deletes a branch when it is merged, `dev` too, and turns the open pull requests to
  `main`: push `dev` again from `main`'s commit and turn them back.
- SECURITY.md holds: what the "Security" lines of an unreleased version are about is
  not explained in public before the release.
- `ci full` is green on GitHub even when its job `diffs` is red: look at every job.
  It compares our readers with the rivals', and what it finds has been real.
- Before a push that touches `lib/`: add new files to git first (`gate.text` and its
  like look only at what git has), then the suite, `gate.misra`, clang-tidy, and the
  sources through `x86_64-w64-mingw32-gcc`, where `long` has 32 bits and windows.h
  takes names such as `near`, `far` and `small`.
- Two builds differ by up to 9% in time through the layout of the code alone: count
  the instructions as well before a gain or a loss is believed.
- `cfb_compare` builds the library only when CMake configures: configure again, and
  see that the two programs differ, before you believe that nothing changed.
- Dr. Memory 2.6.0 was tried and is not taken: it ends with SIGFPE before the program
  starts. Valgrind on Linux and the job `sanitize-windows` do its work.
