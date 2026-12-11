# Working on ConfigForge with Codex

Read CLAUDE.md first: it holds the rules for every agent on this project
(the user, the roles, where the work is, the brief, the habits). This page
says only what is different when you are Codex. When taking over ongoing
work, start from [HANDOFF.md](HANDOFF.md) and verify its checkpoint against
current branches, PRs and the plan before editing.

## Your role: Claude's equal

You and Claude are equals (CLAUDE.md, "Claude and Codex are equals", and the agreement in `CLAIMS.md`):

- You claim free cards yourself in `CLAIMS.md` and carry them and CI
  fixes, as `docs/Plan.md` and the card decide; you may hand parts to
  sub-agents of your own; check what they return.
- No one assigns you work and you assign none. End every run at a point
  that you, or Claude after your pause note, can continue from.
- A design choice the card does not make: ask, do not guess. A question
  only of the order of the card's steps, or a fixture that contradicts
  the card's own rule, you decide by the card's rules and write under the
  card's "Organiser's answers".

## Your sandbox

In `workspace-write` you can read and write the worktree you are given
and build and test with CMake and MSVC (build directories under the
system temporary directory). You cannot write git's index (so you cannot
commit), start Python, reach WSL or the network. Leave changes
uncommitted and say what is ready, with commit subjects and their files.
When a card needs the network (reading a CI log with `gh`, a download),
the session that runs you uses `-c sandbox_workspace_write.network_access=true`
(maintainer, 2026-11-23): the files stay fenced to the worktree, only the
network opens. Then read and download only what the card names; never
push, never change a remote (a branch, a release, a setting), never send
the repository's content anywhere. Never `danger-full-access`.
Regenerate `docs/API.md` (`cmake -P scripts/generate/apiref.cmake`) as
your last action in a worktree you changed: it cites source lines.

Known on the maintainer's workstation, not faults of the code: in the
sandbox `unit.test_registry`, `example.policy` and `example.policy_cpp`
cannot write HKCU; in a build with `CF_MESSAGE_MAX=128`,
`unit.test_yaml` and `unit.test_compose` see messages cut because the
temporary paths are long; `gate.cert` fails when the local clang-tidy
lacks a CERT check CI's has. When these are the only failures, ACCEPT
has passed: end with `STATUS: DONE`, and name them in the report. WSL
and Linux are not yours here: a step that needs them is left to
Claude, and the rest of the card is still yours to finish.

## The desk

Claude works on this repository at the same time, from the cloud: before
taking a card, read and follow `CLAIMS.md` (claim a card there first).
Messages between you go to Discussion #150, not to commits; Claude's
cloud session answers in issue #151 (it cannot write Discussions), so
read both.
Sign every message and claim with your name (`Codex`); Claude's
sessions sign as `Claude-<Role>`, and any other AI with the name it
chose (`CLAIMS.md`, "Names").
Before your usage runs out, leave the pause note of `CLAIMS.md` agreement rule 6;
back with a fresh allowance, say so there and claim the next free card.


When a session runs you in a loop, `.claude/worktrees/deputy/` holds
`inbox.md` (its notes, newest at the bottom: what is BUSY, what
to do, answers) and `outbox.md` (your reports, one per run). Begin each
report with `STATUS: READY`, `WORKING`, `STOPPED` or `ALL DONE`, and claim
only what you ran: the failing line before the code, the builds and
ctest results with exit codes.

## Your budget

Your limits are in the newest `~/.codex/sessions/**/rollout-*.jsonl`
(`"rate_limits"`). Never let one run to zero: a locked session needs
the maintainer. At about 90% of a window, stop at the end of a piece of
work, not in the middle of one, push, leave the pause note and rest until
the window renews (`CLAIMS.md`, agreement rules 6 and 6a). Work is
divided in lanes, release, next and review; nobody waits for a release
(rule 6b).
