# ConfigForge Doctor

**ConfigForge Doctor** answers "why is this value what it is?" before deployment
rather than after an incident.

It is a command-line tool, not a library feature. It consumes **provenance reports**
produced by ConfigForge (or by an adapter over a foreign ecosystem), compares them,
and applies rules that a single running process cannot apply to itself.

The library answers the question for one process, now. Doctor answers it for two
environments, before the deployment happens.

---

## By example

```sh
$ configforge doctor lint staging.json
CFD001  error   server.port  app.ini:2:1 always loses to app.ini:9:1, set later
                             by the same source; editing it has no effect
CFD010  warning user-file    supplies 2 value(s) and wins none; everything it
                             sets is shadowed, e.g. staging.ini:3:1
CFD007  error   api.token    sensitive, and supplied on the command line at
                             argv[1], which every user of the machine can read

$ configforge doctor diff prod.json staging.json
CFD002  warning server.host  same value, from 'env' here and 'user-file' there
CFD014  info    db.password  sensitive value differs (by digest)

$ configforge doctor blame server.port prod.json staging.json   # oldest first
BLAME   info    server.port  from 'cli' since staging.json: value changed, now
                             from 'cli' rather than 'env'
```

```sh
$ configforge doctor lint prod.json --baseline .configforge-baseline --fail-on warning
CFD008  warning log.level    no source configured this; the default applies

1 new finding(s): 0 error, 1 warning, 0 info; 1 accepted by the baseline

$ configforge doctor lint prod.json --format sarif > doctor.sarif   # for the pull request
```

The same rules are a library, `cf_doctor.h`, for a program that lints
itself in process - a service refusing to start in production with a
password from the command line, a test asserting there are no findings.

A baseline records what is already there as accepted, one line per
finding, so only new ones fail. The commonest way a lint tool dies is
two hundred findings on its first run against a repository that already
exists: nobody fixes two hundred things, so everybody turns the tool off
and the fifteen that mattered go with the rest. An entry that no longer
matches anything is reported — a rule that stopped firing is either a
fix worth noticing or a rule that quietly broke — but it does not fail
the build, because failing would make people stop keeping the file
rather than start pruning it.

Severity is the project's to choose, in a file of the same shape:
`CFD010 error`, `CFD011 off`, or `CFD008 error production` for one
profile. That last form is what profiles are here - a label on the
report that a rule's severity can follow, not a concept in the library.

Reports do not have to come from this library. `configforge doctor import-git` turns
`git config --list --show-origin --show-scope` into one, and every
command above runs on it unchanged - a scope that wins nothing is
CFD010 there too. `configforge doctor import-spring` does the same for Spring Boot's
`/actuator/env`, `configforge doctor import-dotnet` for .NET's `GetDebugView()`,
and `configforge doctor import-systemd` for `systemd-analyze cat-config`; none
re-implements its ecosystem's precedence, and each writes down only
what the ecosystem itself published.

Doctor reads provenance reports and never resolves configuration itself,
which is what keeps it from becoming a second implementation of every
ecosystem's precedence rules. Reports can be value-blind: presence,
origin, length and a digest, which is everything an audit needs and
nothing a leak would want.

---

## 1. Purpose

Three questions motivate the tool. None of them can be answered by looking at a
configuration file, and none of them are answered by existing tooling.

**Which values are set but unreachable?** A key is defined in `app.toml`, and a
higher-precedence source always supplies it. Editing the file does nothing. This is
the most common real configuration defect and nothing reports it today.

**Which values agree by coincidence?** Production and staging both resolve
`database.pool_size` to 32. Production reads it from the environment; staging reads it
from a file baked into the image. A value diff shows no difference. The next time the
environment variable is missing, the two environments behave differently.

**Which overrides exist in one environment and not the other?** A key is overridden by
a command-line flag in staging and not in production. The code path exercised during
testing is not the code path that runs in production.

---

## 2. What It Is Not

* Not a resolver. It never computes configuration; it reads reports.
* Not a secret store, and it does not need to see secret values.
* Not a manifest validator. Manifests are `conftest`, `kubeconform` and `helm --dry-run`.
* Not a runtime daemon. It runs in CI and on a developer's machine.
* Not a replacement for `explain()`. It is `explain()` applied across environments.

---

## 3. The Gap It Fills

Existing tools work in one of two layers and neither reaches the value a process
actually sees.

| Tool class | Examples | What it validates | What it misses |
| ---------- | -------- | ----------------- | -------------- |
| Manifest | `helm --dry-run`, `kubectl diff`, `conftest`, `kubeconform` | manifest structure and policy | the value after precedence resolution |
| Secret store | Vault, Doppler, Infisical | drift inside that store | every other source in the chain |
| Single-process introspection | Spring `/actuator/env`, .NET `GetDebugView()`, `git config --show-origin` | one process, one moment | no diff, no rules, no CI integration |
| File linting | `dotenv-linter` | one file's syntax | precedence, contract, cross-environment |

Doctor occupies the empty cell: **resolved value, with origin, compared across
environments, with rules.**

The closest conceptual precedents are `terraform plan` (show the effect before
applying) and `systemd-analyze cat-config` (show the merged result with origins).
Neither applies to application configuration.

---

## 4. The Provenance Report

The report is the only interface between Doctor and anything else. Its schema is
specified in `Decisions.md` (D-16) and is a Phase 1 deliverable of the library.

```text
schema version
profile label                     e.g. "production"
producing application and version
library version
timestamp
policy summary                    effective precedence, per-parameter overrides
per key (the key space is flat; see the value model)
    definition    type, required, default, sensitive, deprecated, unit, array mode
    candidates    per source: present, value or redacted form, rejection reason
                  and its kind (`reason_kind`; for a secret, a fixed wording)
    selected      source and reason
    warnings      unknown keys, coercions, deprecated usage
```

The report is also readable *by the library*, not only by Doctor. See Report Replay in the
specification: a full report loaded as a source reproduces a production configuration
locally. That is why the schema belongs to the library rather than to this tool, and why a
value-blind report must be structurally distinguishable from a full one.

If an integer definition has a unit, its definition object includes the
`unit` name. The value and range are expressed in base units.

Declared scalar lists retain the flat `<key>.<index>` and `<key>.count`
entries. Their definition metadata adds a `list` object with `key`,
`merge` (`replace` or `append`), and `separator` (one character, or
`null` for no splitting). A list root's default is an array; an element's
default follows its actual default candidate, not its final appended
index. Sensitive defaults are absent from blind reports.

A key nobody defined whose name is a typo of a sensitive key's (D-84) is
kept as that secret: its entry has `like`, the name of the secret it
looks like, beside `"definition": null`, its blind candidates carry a
digest and no value, and Doctor treats it as sensitive.

Candidates moved by append merging carry `written_key`, their original
source-local key. Aggregate counts have `synthesized: true`: they are not
another assignment or a duplicate exposure by that source. A running
restart-only list held through reload has `pinned: true` on its held
candidates. These are additive schema-1 fields; readers that do not use
them can ignore them. Full Report Replay loads the resolved list as an
append base, so lower defaults are not appended again.

A candidate that is its definition's declared default carries
`declared_default: true` (an aggregate count never does). Ranks cannot say
it: a caller's own source may share the defaults' rank, and a derived
configuration stands in for the defaults it was built from. A report
without the mark is older; Doctor then takes a candidate from a source of
the kind `default`, or one named `default`, as the default.

`fingerprint` is the configuration's `cf_fingerprint_text`: "fnv1a:"
and sixteen hex digits, the `cf_fingerprint` a reload's log events and
a trace carry, so a report can be matched to them with one field; or,
when the program chose SHA-256 (`cf_builder_fingerprint`, D-184),
"sha256:" and 64 hex digits, which the log events, still FNV-1a, do not
match. With a digest function of the program's own
(`cf_builder_digest_fn`, D-185) it is that function's name and digits, which
Doctor compares and cannot recompute (no CFD019). A secret enters it only as
the digest a blind report shows, so it is the same in a full and a blind
report of one configuration. Doctor shows it in `dump` and in Markdown,
where a diff says whether it changed. An additive schema-1 field; a
report without it is older.

A source that read a document - a file, a document in memory, a document in
an environment variable - carries `format` (the codec's name) and
`format_how` (`named`, `extension` or `content`, D-73) in its entry of
`sources`: what it was read as, and why. Other sources have neither. Additive
schema-1 fields; a report without them is older, and Doctor then prints
nothing of the kind. `doctor explain` prints them beside each candidate's
place: `[toml: content]`.

The report is produced in two ways:

* **Predicted.** Doctor resolves offline from files and a declared environment. Used
  for the change under review.
* **Observed.** The running process emits its own report at startup. Used as ground
  truth for an environment the CI job cannot enter.

---

## 5. Value-Blind Mode

This is the decision that determines whether the tool is deployable at all.

Production values cannot be brought into CI. If Doctor requires them, it will not be
adopted in the environments where it matters most.

In value-blind mode a report carries, for every sensitive key:

```text
present          yes / no
origin           which source supplied it
length           integer
digest           producer-specific change fingerprint
```

Every rule in section 8 except the type and range checks operates on presence, origin
and digest alone. Doctor can therefore audit a production environment without ever
seeing a production credential, and the digest still detects "the value changed"
without revealing what it changed to.

The native writer's `fnv1a:` digest is an unsalted, non-cryptographic
change fingerprint, not proof of equality or protection against guessing.
It covers the complete text byte sequence, including embedded NUL.
Reports from releases through 1.0.0 used the numeric formatting buffer
for text: long sensitive values could carry length zero and the empty
fingerprint. Regenerate those reports before relying on comparisons.

This works because it reuses the redaction mechanism from `Decisions.md` D-13. One
mechanism, two features.

---

## 6. Collecting a Production Report

The gap Doctor must cross is that CI cannot resolve production configuration. The
answer is that production reports itself.

```text
Deploy N
    application starts
    emits observed report (value-blind)
    report stored as a build artifact

Deploy N+1 in CI
    Doctor computes the predicted report for the change
    Doctor diffs predicted(N+1) against observed(N)
    rules run over the pair
```

Two consequences follow. The library needs a startup-time report emission hook, which
is small and belongs to Phase 1. And the very first run has no baseline, which is what
the baseline mechanism in section 9 handles.

**From a running program.** On POSIX, Doctor can read from a Unix socket or
a program listening on loopback or a private network. The program accepts a
connection and passes the descriptor to `cf_serve_report`.
See [the serving example](https://github.com/develooper1994/configforge/blob/6b0728a1baf37ae4eef5089713e458a6171f6586/examples/c/serve.c). Doctor writes the value-blind
report to standard output.

```sh
configforge doctor pull unix:/run/myapp.sock > report.json
configforge doctor pull --timeout 5 http://127.0.0.1:8080/report > report.json
configforge doctor pull --max-size 1048576 'tcp:[::1]:8080' > report.json
```

`http://` defaults to port 80 and path `/report`; `tcp:` requires a
port and always requests `/report`. Doctor connects only to resolved
loopback, RFC 1918 IPv4, and unique-local IPv6 addresses, including
IPv4-mapped IPv6 addresses in the allowed IPv4 ranges. It does not use TLS,
credentials, or proxies, and does not follow redirects. Do not expose the
report endpoint on an untrusted network.

Place both options before the target. `--timeout <seconds>` defaults to
10 seconds and applies to connecting and each wait for the response;
synchronous system name resolution happens first and is not bounded by
this option. `--max-size <bytes>` defaults to 16777216 (16 MiB) and counts
the entire response, including headers. A value of `0` explicitly
disables the respective limit.

---

## 7. Commands

The program is `configforge-doctor`; `configforge doctor` runs it
(docs/Tools.md). It was also installed as `doctor` in 1.7.x; that name went
in 1.8.0.

Two commands an earlier draft of this section listed are not in the
program. `parity` is part of `diff`: which keys exist in one environment's
contract and not in the other's is CFD012. `emit` is not a command: a
report is written by the library's `cf_report`, in the program that
resolved the configuration (section 6).

```text
configforge doctor pull [--timeout <seconds>] [--max-size <bytes>] <target>
    read a value-blind report from a running program and write it to stdout
    target: unix:<path>, http://<host>[:<port>][/path], or tcp:<host>:<port>
    (on Windows: Windows 10 and later)

configforge doctor explain <key> [--report R]
    single key, full candidate chain, selection reason

configforge doctor dump [--format table|json|md] [--blind]
    the full matrix for one environment

configforge doctor diff <reportA> <reportB> [--schema <contract>]
    value differences, origin differences, shadow differences, presence
    differences, and defaults that differ where a key takes one

configforge doctor history <report>... [--key K]
    each change from one report to the next, oldest first: a key added or
    removed, a value changed (by digest for a secret), a value from another
    source, and a step nothing can compare; never the value itself

configforge doctor blame <key> <report>...
    the report since which <key> has been as the last report has it, and what
    changed there; "at least" when an earlier step cannot be compared

configforge doctor drift <report>... [--key K] [--by-source] [--files-from LIST]
    one report a host, in no order: each key they do not all agree on, with
    the reports grouped by what they hold; a secret's value is never shown.
    Fails on a warning by default (section 7e)

--redact-all    (dump, explain, lint, diff, history, blame)
    show no value of any key, as if each were a secret: a finding says that a
    value changed, was refused or came from somewhere, not what it is. A flag
    that takes no value. Comparisons still use the values a full report
    carries, and CFD007 and CFD019 say what they said (D-86)

configforge doctor lint <report> [--rules R] [--baseline B] [--format text|sarif|markdown]
                         [--base <before> --only-changed] [--schema <contract>]
    rule catalogue against a single report

--schema <contract>    (lint, diff)
    hold the reports to a contract too, a JSON Schema as `configforge gen
    schema` writes one: CFD012 then also says which keys it and a report do
    not share (D-284)

configforge doctor --version
    the version, and the commit Doctor was built from: "ConfigForge Doctor 0.3.0 (20d0f4b)"
```

`check` and `gen` are `configforge gen check` and `configforge gen` since 1.7.0
(7d), and `formats` is `configforge codec formats` (docs/Tools.md). Doctor ran
all three in 1.7.x; since 1.8.0 it does not know them, and answers them with
the usage and exit 2, as it answers any command it does not know.

`explain` and `dump` are convenience wrappers over the library's own capability, made
available without adding a flag to the host application.

### 7d. A contract without the program

Moved to docs/Tools.md, `configforge gen`.

### 7a. Querying a report with jq

A report is JSON with a published schema, so a question the commands do not ask is a jq
filter away - no code here, and no second query language to learn (Roadmap.md says why
one was decided against). Each of these was run against a fixture report:

```sh
# Which keys did the environment win?
jq -r '.keys | to_entries[] | select(.value.selected.source == "env") | .key' report.json

# Every losing candidate, from which source, and where it was set.
jq -r '.keys | to_entries[] | .key as $k | .value.candidates[]
       | select(.outcome == "shadowed") | "\($k)  \(.source)  \(.at // "-")"' report.json

# The sensitive keys, and the source each one came from.
jq -r '.keys | to_entries[] | select(.value.definition.sensitive == true)
       | "\(.key)  \(.value.selected.source)"' report.json
```

The shape they rely on: `keys` maps each key to its `definition` (or `null`), its
`candidates` in precedence order - each with `source`, `at`, and an `outcome` unless it
was selected - and the `selected` source, which is `null` for a key no candidate won.

#### Drawing a report's references

The edges of a report are three, and a report holds nothing else that is one: a
reference (a candidate's `written`, the text as written, with `${a.b}` among it), a rename
(a definition's `replaced_by`) and a source (a key's `selected.source`). Each filter
below is a jq program of its own; save it to a file and run `jq -r -f FILE report.json`.
Each writes a whole graph - Graphviz DOT (`dot -Tsvg`) or Mermaid - so the file can be
given to the renderer as it is. They were run against a fixture report
(`tests/doctor/graph_jq.cmake` runs them again on every build where jq is installed,
and says `skipped` where it is not; `tests/doctor/graph.expected` holds what they print).
Mermaid IDs encode the whole label with an identifier-safe Base64 spelling.
Labels stay readable, and distinct keys such as `paths.root` and
`paths_root` cannot share a node.

Which keys does a value come from? A reference is `${key}`: keys, no nesting
(Decisions.md, D-10), so one pattern finds them all:

```jq
# dot-references
[ .keys | to_entries[] | .key as $k
  | .value.candidates[]? | (.written // empty)
  | scan("(?<![$])\\$\\{([^}]+)\\}") | "\($k | @json) -> \(.[0] | @json) [label=\"ref\"]" ]
| unique | ["digraph references {"] + . + ["}"] | .[]
```

```jq
# mermaid-references
def id: "node_" + (@base64 | gsub("\\+"; "_p") | gsub("/"; "_s") | sub("=+$"; ""));
def node: "\(id)[\(. | @json)]";
[ .keys | to_entries[] | .key as $k
  | .value.candidates[]? | (.written // empty)
  | scan("(?<![$])\\$\\{([^}]+)\\}") | "\($k | node) -->|ref| \(.[0] | node)" ]
| unique | ["graph LR"] + . | .[]
```

Which key replaced which? A key renamed, `old.name` by `new.name`, is a definition
with `replaced_by`:

```jq
# dot-renames
[ .keys | to_entries[] | select(.value.definition.replaced_by != null)
  | "\(.key | @json) -> \(.value.definition.replaced_by | @json) [style=dashed,label=\"replaced_by\"]" ]
| unique | ["digraph renames {"] + . + ["}"] | .[]
```

```jq
# mermaid-renames
def id: "node_" + (@base64 | gsub("\\+"; "_p") | gsub("/"; "_s") | sub("=+$"; ""));
def node: "\(id)[\(. | @json)]";
[ .keys | to_entries[] | select(.value.definition.replaced_by != null)
  | "\(.key | node) -.->|replaced_by| \(.value.definition.replaced_by | node)" ]
| unique | ["graph LR"] + . | .[]
```

Where did each key's value come from? The selected source of every key that has one:

```jq
# dot-sources
[ .keys | to_entries[] | select(.value.selected != null)
  | "\(.key | @json) -> \("source:\(.value.selected.source)" | @json) [style=dotted]" ]
| unique | ["digraph sources {"] + . + ["}"] | .[]
```

```jq
# mermaid-sources
def id: "node_" + (@base64 | gsub("\\+"; "_p") | gsub("/"; "_s") | sub("=+$"; ""));
def node: "\(id)[\(. | @json)]";
[ .keys | to_entries[] | select(.value.selected != null)
  | "\(.key | node) -.-> \("source:\(.value.selected.source)" | node)" ]
| unique | ["graph LR"] + . | .[]
```

A blind report (the usual one) carries no `written` for a secret, as it carries no value: a
sensitive key's references are not drawn, and a key that refers to a secret is drawn
as any other. A template (`CF_CAND_TEMPLATE`) has no `written` either. What these
filters do not draw is a cycle, and none can be drawn from a report: the library refuses
one when the configuration is built (`cf_builder_create` fails, "its references lead back
to it"), so no report of it exists. A reference to a key with no value is refused the same
way; a text with a malformed `${` is refused as an invalid value (`reason_kind`
`reference`), and has no edge.
`sources` lists every source with its `kind` and `rank`.

---

## 7b. As a library

Everything above is also `libconfigforge_doctor`: `cf_doctor.h`,
installed with the configuration library as
`ConfigForge::configforge_doctor`. The command line is that library with
argument parsing and printing around it, so the two cannot disagree
about a rule.

| Call | What it does |
| ---- | ------------ |
| `cf_doctor_new`, `cf_doctor_free` | a context; findings accumulate in it until it is freed |
| `cf_doctor_lint(d, cfg, profile, &err)` | lint a configuration in process: its full report is written in memory, read as `doctor lint` reads a file, and wiped |
| `cf_doctor_lint_report`, `cf_doctor_lint_file` | lint a report held as text, or in a file |
| `cf_doctor_diff`, `cf_doctor_diff_report`, `cf_doctor_diff_files` | `doctor diff`, on two configurations, two texts or two files |
| `cf_doctor_history_files`, `cf_doctor_blame_files` | `doctor history` and `doctor blame` over report files in the caller's order, oldest first: every file is read before anything is recorded, and room for every finding is reserved first, so an unreadable report or a full heap adds nothing |
| `cf_doctor_drift_files` | `doctor drift` over a set of report files, one a host (1.9.0) |
| `cf_doctor_report_open`, `_about`, `_key`, `_find`, `_value`, `_lint`, `_diff`, `_close` | read a report as `doctor dump` and `doctor explain` do: what it says of itself, its keys and who gave each a value, a secret's never shown; and lint or compare the reports that are open (2.18) |
| `cf_doctor_accept`, `cf_doctor_baseline` | a baseline entry, or a `--baseline` file |
| `cf_doctor_severity`, `cf_doctor_severity_file` | a severity line, or a `--severity` file |
| `cf_doctor_count`, `cf_doctor_finding`, `cf_doctor_count_at` | the findings, each with its rule, level, key, place and message |
| `cf_doctor_level_rank`, `cf_doctor_place` | a level as a threshold, and the line and column in a place (2.18) |
| `cf_doctor_drift_min_reports`, `cf_doctor_note` | `drift --min-reports`, and why CFD023 was left undecided (2.18) |
| `cf_doctor_stale_count`, `cf_doctor_stale` | baseline entries that matched nothing |
| `cf_doctor_rule_count`, `cf_doctor_rule_id`, `cf_doctor_rule_text`, `cf_doctor_predicted_rule` | the catalogue below, and the rules that a predicted report turns off |
| `cf_doctor_live_check` with a `cf_doctor_gate` | the check a `cf_live` reload passes through: each snapshot linted before readers have it, refused on a finding at the gate's level; the gate starts from `CF_DOCTOR_GATE_INIT`, as the library's other structs do (D-51) |

Nothing in it prints, and nothing in it is global: two contexts can run
at once, one thread to a context. It is static, so there is one ABI to
keep - the configuration library's - and it is not part of the
configuration library at all, which is how the line in section 2 holds:
a program that reads configuration does not carry the rules that audit
it unless it asks for them.

**From Python**, `bindings/python/src/configforge_doctor.py` runs the `configforge-doctor`
program and reads its SARIF output - so a script sees exactly what a CI
job sees, from the same rules and severities, and there is no ABI to
keep, the library being static:

```python
import configforge_doctor as doctor

for f in doctor.lint("app.json", baseline="doctor.baseline", fail_on="never"):
    print(f.rule, f.level, f.key, f.message, f.file, f.line)
```

`lint`, `diff`, `history`, `blame` and `version`; `DoctorError` for input
Doctor cannot use. The standard library only. `doctor.python` holds it to
the fixtures.

### 7c. A sequence of reports

`diff` compares two environments; `history` and `blame` follow one
service through its deployments. The reports are given oldest first, and
that order is the only one Doctor uses: a report's `generated` time says
when it was written, which a re-run of an old build would get wrong.

```text
$ configforge doctor history prod-0912.json prod-0919.json prod-0926.json
HISTORY info    server.host   prod-0919.json: same value, now from 'user-file' rather than 'env'
HISTORY info    db.password   prod-0926.json: value changed (by digest), still from 'env'
HISTORY info    server.port   prod-0926.json: value changed, now from 'cli' rather than 'env'
```

Findings come step by step, and within a step in the later report's key
order. Each names the later report of the step and is placed where that
report says the value was set. Comparison is `diff`'s: shown values are
compared as text, redacted ones by digest, and a step where one report
has only a digest and the other none to match is reported as not
comparable rather than as unchanged. A secret's change says "(by
digest)" whether the reports are blind or full. No message carries a value or a
digest, so a history can go into a ticket the reports themselves would
not. A change is `info`; `--fail-on info` fails a run on any change.
Every report is read before anything is recorded, so an unreadable one
is exit 2 with no partial history, as is a `--key` or a `blame` key that
none of the reports has. The fingerprint limits in section 5 apply: a
digest match is evidence, not proof.

### 7e. A set of reports

`diff` compares two environments and `history` follows one service through
time. `drift` asks the question of a fleet: with one report a host, which keys
do the hosts not all agree on, and which hosts are the odd ones? The reports
are given in no order; two at least, 1024 at most.

```text
$ configforge doctor drift web-1.json web-2.json web-3.json web-4.json web-5.json
DRIFT   warning db.password                  differs (by digest): value 2 in web-4.json; value 1 in web-1.json, web-2.json, web-3.json, web-5.json
DRIFT   warning feature.flag                 differs: absent from web-5.json; 'on' in web-1.json, web-2.json, web-3.json, web-4.json
DRIFT   warning log.level                    differs: 'debug' in web-3.json; 'info' in web-1.json, web-2.json, web-4.json, web-5.json

3 new finding(s): 0 error, 3 warning, 0 info
```

A key on which every report agrees is not mentioned. For each key the
reports are put in groups, first fit in the order given: a report joins the
first group whose first member holds the same value, and a report that lacks
the key, or has it with no source that won, groups with the others like it.
A finding lists the groups smallest first, so that the odd host is read before
the rest, each with its reports as named on the command line, five at most and
then "and N more". A key that takes more than 16 different values says so and
names no one: a hostname is one finding, not a page. Findings come in the key
order of the first report that has each key. `--key K` limits the run to one
key; one that no report has is exit 2.

Drift compares whether the key is present and the value it ends up with,
including a default. By default, a host that sets the port in a file and
another that sets it in the environment agree if the port is the same.
Add `--by-source` to compare and show each value's source kind, such as
`file` or `env`.

```text
$ configforge doctor drift web-1.json web-2.json web-3.json --by-source
DRIFT   warning log.level                    differs: 'info' from file in web-3.json; 'info' from env in web-1.json, web-2.json
```

`--files-from LIST` appends report paths to those on the command line. The
list can supply all the paths, one per line, with either LF or CRLF endings.
Blank lines and lines beginning with `#` are skipped. Paths may be up to
4095 bytes. Use `--files-from -` to read the list from standard input.

```sh
configforge doctor drift --files-from hosts.txt
```

A secret is never shown. A key that is sensitive in any of the reports is
compared by digest and its groups are "value 1", "value 2", numbered in the
order they first appear, in text, SARIF and Markdown, from a full report as
from a blind one; `--redact-all` does the same for every key (the message then
says "not shown: --redact-all"). Where one report holds only a digest and
another has none made the same way (digests under different keys, D-85), the
key is not said to drift: it is CFD020, `info`, "cannot be told".

The exit status is the one of every command: 0 when no finding reaches the
`--fail-on` level, 1 when one does, 2 for a report that cannot be read, a key
none of the reports has, fewer than two or more than 1024 reports, or a
command line Doctor does not know. The one difference is the default level:
a drift is a `warning`, and a command that asks whether a fleet is the same has
to answer in its status, so `drift` fails on a warning unless `--fail-on` says
otherwise (`--fail-on info` also fails on a set that cannot be compared;
`--fail-on never` reports and exits 0). A baseline line `DRIFT log.level`
accepts a drift that is known. The formats are `--format text|sarif|markdown`;
SARIF's artifact is the first report. Every report is held in memory while
the run lasts, as `history` holds them: 1000 reports of 200 keys (20 MB of
files) took 4 seconds and 243 MB in an unoptimised build.

## 8. Rule Catalogue

Each rule has a stable identifier so it can be suppressed individually. Rules marked
**blind-safe** operate without value access.

| ID | Rule | Default severity | Blind-safe |
| -- | ---- | ---------------- | ---------- |
| CFD001 | **Unreachable value.** A key is set where it can never win: the same source sets it again later in the same file or command line, and within one source the later occurrence wins. | error | yes |
| CFD002 | **Origin drift.** Same value in both environments, different source kind. | warning | yes |
| CFD003 | **Shadow divergence.** Overridden in one environment, not the other. | warning | yes |
| CFD004 | **Missing required.** Required key resolves to nothing. | error | yes |
| CFD005 | **Undefined key present.** A source key matches no definition; nearest match suggested. | warning | yes |
| CFD006 | **Contract violation.** Value fails type or range. | error | no |
| CFD007 | **Sensitive value from an unsafe source.** Key marked sensitive is supplied on the command line, or by a file every user of the machine can read. Whether a file is committed to version control is deliberately out of scope: that is the repository's business, not the configuration's. Off on predicted reports. | error | yes |
| CFD008 | **Default-only in production.** Key resolves to its built-in default with no source supplying it. Benign in development, worth knowing in production, so its severity follows the report's profile. Off on predicted reports. | info; warning in `production` | yes |
| CFD009 | **Deprecated key still set.** | warning | yes |
| CFD010 | **Dead source.** A configured source wins for no key at all; everything it sets lost to precedence. A warning rather than an error, because a system file wholly overridden by a user's is often what somebody meant. | warning | yes |
| CFD011 | **Present but empty.** Distinguishes empty from absent. | warning | yes |
| CFD012 | **Parity gap.** Key present in one environment's contract and absent in the other's; with `--schema`, in a contract and not in a report, or the other way (D-284). | warning | yes |
| CFD013 | **Precedence inversion.** Policy places a less specific source above a more specific one for a parameter. | info | yes |
| CFD014 | **Digest change on a sensitive key** without a corresponding change entry. | info | yes |
| CFD015 | **Array truncation hazard.** An element lies at or beyond the length the winning `<key>.count` gives its array - most often a longer list in a lower-precedence file under a shorter count from the command line - and was discarded. The finding names the count and where it came from. | warning | yes |
| CFD016 | **Policy violation.** A source outside the key's per-parameter policy supplied it. The library rejected the candidate (D-33); this is where that becomes loud. | error | yes |
| CFD017 | **Default drift.** In a diff, a key takes its declared default on one side or both, and the two defaults differ, or one side has none. A program's new default reaches every deployment that never set the key, and no configuration file shows it: `configforge doctor diff deployed.json upgrade.json` names those keys before the upgrade does. Where both sides take their defaults, this is the finding and the value difference is not repeated. | warning | yes |
| CFD018 | **Set but never read.** A source set the key and the program never read it: a setting that changes nothing, most often one the program has stopped reading. Only a report from a program that tracks its reads (`cf_builder_track_reads`) carries the evidence, and only for reads before the report was taken, so take it once the program has done its work. A key whose default won is not a setting and is not reported. Off on predicted reports. | info | yes |
| CFD019 | **Fingerprint mismatch.** The `fingerprint` a report states is not the one its own keys give. Doctor recomputes it of the kind its prefix names - each selected value in key order, with its type, a secret by the digest a value-blind report carries - using the library's own steps (`cf_fp_entry`, D-184), so a report edited by hand, cut short, or written by a build that got it wrong says one thing and shows another. A report without the field (written before 1.1) is not an error, and neither is one it cannot check, such as a secret whose type it does not give. | error | yes |
| CFD020 | **Digests not comparable.** Two reports carry a secret's digest made under different keys, or one under none (D-85), so whether the secret changed cannot be said; or their `fingerprint`s are of different kinds, `fnv1a:` and `sha256:` (D-184), so whether the configuration changed cannot be told from them. Give both programs the same digest key and fingerprint kind, or compare reports from one. | info | yes |
| CFD023 | **Defined but never read, over a set of reports.** `drift` over reports that tracked reads (`cf_builder_track_reads`) names a key the first report defines and no report read. One run cannot prove a definition dead, so the rule needs at least 3 reports (`--min-reports <n>` changes the floor, 2 at least); with fewer, or with a report that did not track reads, it leaves one note on stderr and no finding. Give reports from every way the program runs. | info | yes |
| CFD021 | **Read of a key the contract does not have.** A program that tracks its misreads (`cf_builder_track_misreads`) read a key it does not define, or read a key as another type than it has; the library returned the caller's default, and nobody was told. One finding a misread, from a report taken once the program has done its work (a misread is recorded when it happens). | warning | yes |
| CFD022 | **Sensitive value in a checked file.** A predicted report records a file candidate for a sensitive key or a D-84 typo, even if it lost. The finding names the key and its source location, never its value. It does not inspect the repository or infer that the file was committed. | error | yes |

`HISTORY` and `BLAME` are not rules of a configuration but records of a
sequence (section 7c): each is `info`, and a severity file, a baseline or
`--fail-on` treats them as it treats any identifier. `DRIFT` is the record of
a set (section 7e), and a `warning`.
**What one report can prove.** The first draft of CFD001 read "a key set in a source
that can never win", and the natural implementation — every shadowed candidate — is
wrong twice over. A file shadowed by an environment variable here may win in the next
environment, where the variable is unset, so one report cannot prove "never"; and a
finding per shadowed key buries the real one under precedence working as designed. Two
rules came out of it instead. CFD001 is the case that *is* provable: the same origin
sets the key twice, the later line wins wherever the file is read, and editing the
earlier one has no effect. CFD010 is the aggregate: a source that wins nothing at all.

**One problem, one finding.** A rejected candidate is reported by the rule that owns the
rejection — CFD006 for a contract, CFD016 for policy, CFD015 for truncation — and by no
other. A secret on the command line used to be three errors at once (CFD006, CFD010 and
CFD016), and a report that says one thing three times teaches its reader to skim.

**A key nothing won is still a key.** An optional key with no default, whose only value
came from a source its policy refuses, is in the report with `"selected": null`, and
Doctor reads it as it reads any other: CFD016 is how a secret that reached the command
line of such a key is found at all. Doctor used to find keys by their winner, so this
one was in no rule's sight - and a report with no other key was refused as describing
none. CFD004 reads the same state for a *required* key, which the library cannot write:
it will not build a configuration with a required key unset, so that finding comes from
a report another producer wrote.

**Drift is only drift when the values agree.** CFD002 is the same value from a different
kind of source - an environment variable here, a file there - which a diff of the values
shows nothing of. Two values that differ are a difference, and the value diff says so
once; calling it drift as well reported every such key twice, and put a warning on the
commonest difference there is. Kinds are compared, not names: `cli` and `args` are both
the command line. A secret is compared by its digest, so a blind report can be audited;
a digest set against a value - a blind report against a full one - neither agrees nor
differs, and is not reported.

**Doctor never looks at its own disk.** It judges reports from other machines, so
whether a file is world-readable is recorded *by the library, in the report*, at the only
point the file is at hand: `"world_readable": true` on a sensitive candidate that came
from a file. Where the platform cannot say - Windows, where "everyone may read this" is
an access-control walk rather than a bit - the field is absent and the rule is silent,
because an answer that guessed would be wrong in both directions.

**A contract says which side is wrong.** Two reports show that a key is in one of them;
which one should have it, and what both lack, only a contract says. With `--schema`
CFD012 names the keys that a report of the contract always has and this one does not (a
required key and one with a default: a report leaves out what nothing set), the keys that
the contract has no name for, and those it has that the program behind the report does not
define - set, and read by nobody. A deprecated key may be absent, and an element of an
array of tables too. Values are not judged here: the program did that, and CFD006 has
what it refused.

CFD001, CFD002 and CFD003 are the rules that justify the tool. The rest come almost
free once the report exists, and they are what make it worth running every build.

Example output, as the tool prints it:

```text
CFD001  error   server.port   app.ini:2:1 always loses to app.ini:9:1, set later by
                              the same source; editing it has no effect
CFD010  warning user-file     supplies 2 value(s) and wins none; everything it sets is
                              shadowed, e.g. staging.ini:3:1

CFD002  warning database.pool_size
        production: 32  from environment
        staging:    32  from file (bundled in image)
        values agree; sources do not
```

---

## 9. Severity, Baseline and Adoption

The most common way a lint tool dies is producing two hundred findings on first run in
an existing repository. Three mechanisms prevent that, and all three are required from
the first release rather than added after the first complaint.

**Baseline.** `configforge doctor lint <report> --baseline .configforge-baseline` records existing
findings as accepted. Only new findings fail the build, and the tool reports entries
that no longer match anything without failing on them.

As built, the file is one finding per line — `CFD001 server.port`, with `#` comments —
rather than the JSON with a reason field this section first described. It is read in
code review, and a line somebody can delete by hand is a baseline somebody will
actually shrink; the reason goes in the comment above the line.

**Configurable severity.** Every rule's severity is overridable per project, in a file
of the same shape as the baseline and for the same reason - it is read in review:

```text
CFD010 warning              this rule, everywhere
CFD008 error production     this rule, in reports with this profile
CFD011 off                  not this rule at all
```

`configforge doctor lint <report> --severity .configforge-severity`. A profile line wins over a plain
one, a plain one over the profile defaults the catalogue states, and those over the
rule's default. An unknown severity is unusable input (exit 2) rather than a line
skipped: a file half understood leaves the other half silently at its default.

This is also what profiles are for, as D-12 decided them: a label on the report, not a
concept in the library. A rule whose meaning depends on the environment says so in its
catalogue entry, and the severity follows the label.

**Progressive mode.** `configforge doctor lint <report> --base <before> --only-changed` restricts
the rules to what the change under review touched: a key whose candidates - their
sources, outcomes, values and digests, in order - are not the base's, or that only one
side has. Where a value was set is not compared, since moving a line changes nothing.
A finding about a source rather than a key is kept when a touched key came from it.
The rest are counted - "3 on what the change did not touch" - so the run says what it
left out. The change was the missing piece, and the base report is it: the action and
the hook pass `only-changed: true` / `--only-changed` with their base, and the library
has `cf_doctor_only_changed_file`. With a baseline, this is how a large configuration
adopts Doctor one change at a time.

---

## 10. Exit Codes

```text
0   no findings at or above the failure threshold
1   findings at or above the threshold
2   report unreadable, schema version unsupported, unusable options, or
    standard output that did not take what was printed
3   internal error
```

The threshold is `--fail-on error|warning|info|never`, error by default (warning for
`drift`, section 7e). SARIF output
keeps the same exit code, so one invocation can both annotate and gate.

Reports are not comparable when their schema versions differ across a breaking
boundary, or when one is value-blind and a requested rule needs values. Doctor says so
rather than silently skipping rules.

---

## 11. CI Integration

```text
# predicted.json is a report the program wrote with cf_report (section 6)
- run: configforge doctor diff observed-prod.json predicted.json --fail-on error
- run: configforge doctor diff observed-prod.json upgrade.json --fail-on warning
            # an upgrade's changed defaults (CFD017), before it is deployed
- run: configforge doctor lint predicted.json --baseline .configforge-baseline
            --severity .configforge-severity --format sarif > doctor.sarif
```

On GitHub the same is an action in this repository, which builds Doctor
from source and writes SARIF for the code-scanning upload:

```yaml
- uses: develooper1994/configforge/actions/doctor@main
  with:
    report: build/provenance.json
    baseline: .configforge-baseline
- uses: github/codeql-action/upload-sarif@v3
  if: always()
  with:
    sarif_file: configforge-doctor.sarif
```

**On a pull request** it does what a reviewer cannot do by reading the
diff of a configuration file: given the base branch's report as `base`,
it runs `configforge doctor diff` between the two and says which key changes value,
which source would win now, which default an upgrade moved (CFD017) and
which setting the program never reads (CFD018). The findings go to the
log, to the job summary as Markdown (`--format markdown`, which lint, diff,
history and blame print too), and with `comment: true` to one comment on the
pull request, updated on each push rather than added again:

```yaml
permissions:
  pull-requests: write          # for the comment; the summary needs none
steps:
  - uses: develooper1994/configforge/actions/doctor@main
    with:
      report: head/provenance.json
      base: base/provenance.json
      comment: true
```

A pull request that changes configuration files and writes no report can
still be read by key. With `config:` (git pathspecs, one per line) the
action runs `configforge diff` between each matching file's base and head
version (`changes.sh`) and keeps a second comment, apart from Doctor's and
found by its own marker, that lists the keys that changed, per file. It
names keys only and never a value, so a secret cannot appear in it. A file
the readers refuse (an array of tables, until the diff reads those) is
listed as "could not be compared"; at most 50 files are shown and 100
lines of each. With `schema:` (a JSON Schema in the repository, read at the
head commit) each changed key is checked against that contract: a line
beside a file's keys says how many are out of range and how many touch a
secret, and the key's line ends with the flag (`out-of-range`, `secret`).
A key the contract does not define has no flag; a missing or refused schema
fails the step. Without `schema:` the comment says how to ask for it.
`report:` may be left out when only `config:` is given:

```yaml
on: pull_request                # not pull_request_target
permissions:
  pull-requests: write
steps:
  - uses: actions/checkout@v4
    with:
      fetch-depth: 0            # the base commit must be there
  - uses: develooper1994/configforge/actions/doctor@main
    with:
      config: config/**
      comment: true
```

The files of the pull request are read by `git show` and parsed by the
library's readers; nothing from the pull request is executed or sourced.
Use the `pull_request` event, not `pull_request_target`, so that a fork's
change does not run with the base repository's token.

A pull request from a fork has a token that cannot write a comment; the
step says so and passes, and the summary has everything. Only a comment
written by the action's own account is taken for Doctor's and updated:
the login the `comment-author` input names, else the one the token says
it is (a personal token can), else `github-actions[bot]`, which is what
the workflow's own token comments as. The marker alone is not enough,
since anyone can write it. Secrets are
compared by digest and never shown, and the action passes `--redact-all`
unless its `show-values` input is `true` (default `false`), so no other
value reaches the log, the job summary or the comment either: a value that
differs is "differs (not shown: --redact-all)" (D-86). With `show-values:
true` the values that are not secret are shown, as `configforge doctor diff` shows
them - take the reports `--blind` to show none. A
secret is a key its definition marks sensitive, on either side of a
diff, and that holds for a full report as for a blind one: a full
report carries the value, and Doctor compares by it, but no finding,
`dump`, `explain`, history or blame line, and no error the live-reload
gate gives `cf_live`, ever says it - a changed secret is "sensitive value
differs (by digest)", a refused one `<redacted>`. Until 1.5.0 a full
report's secrets were printed by `diff` (VALUE, CFD017), by CFD006, and
by `dump` and `explain`.

**The reason a secret is refused** says the kind and nothing more. The
library decides the kind where it refuses the value, and for a sensitive
key gives the reason the fixed wording of that kind - never the value,
its length, a byte of it, the bounds, or the permitted values:

| Kind (`reason_kind`) | The reason says |
| --- | --- |
| `type` | wrong type |
| `range` | out of range |
| `allowed` | not one of the permitted values |
| `too-short` | too short |
| `too-long` | too long |
| `reference` | a malformed reference |
| `no-value` | a reference names a key with no value |
| `number-range` | a number its type cannot hold |
| `check` | refused by the program |
| `format` | not in its format |

The same wording is in `cf_error`, `explain()`, the log line of a
fallback, a report's `reason`, and Doctor's text, Markdown and SARIF. The
report writes the kind's short name beside it as `reason_kind`; Doctor
shows a secret's reason only when that field is there, since a report
from 1.4.0 or before can quote the value in its reason, and shows the
word "invalid" for one without it. A reference to a key with no value
fails the whole construction, so it is the error and not a refusal on
the chain. The step's exit code is the worst of the lint and the diff at
`fail-on`.

**Before a commit**, the same as a [pre-commit](https://pre-commit.com)
hook, for a project that keeps its reports in the repository:

```yaml
- repo: https://github.com/develooper1994/configforge
  rev: v1.1.0
  hooks:
    - id: configforge-doctor
      files: ^deploy/.*provenance.*\.json$
      args: [--base, deploy/prod-provenance.json, --fail-on, warning]
```

Each staged report is linted, and diffed against `--base` when one is
given. Doctor is `$CONFIGFORGE_DOCTOR`, or is built once from the hook's
checkout into `~/.cache/configforge-doctor/<commit>`; nothing is
downloaded. Without pre-commit, `actions/doctor/pre-commit.sh` is a
`.git/hooks/pre-commit` of its own. The scripts the action and the hook
run - `run.sh`, `comment.sh`, `pre-commit.sh` - are tested by
`doctor.action`, the comment against a stand-in for `gh`.

Output formats: human-readable text, SARIF 2.1.0 (`--format sarif`) and
Markdown (`--format markdown`), a table whose cells escape what would
format, link or end a row. What a report says is text somebody else
wrote, so each format keeps it from doing more than read: in text a
control character - a line break above all, after which `::error` would
be a GitHub Actions workflow command - is written as an escape (`\n`,
`\r`, `\t`, `\xNN`), and in Markdown an `@` cannot form a mention nor a
`://` an autolink (each is written as entities with a zero-width space).
SARIF matters
more than it looks: it makes findings appear inline on a pull request in most forges
without any per-forge integration work. A finding that knows where its value was set
carries the file and one-based line, plus `startColumn` when the report supplies a
column. A variable or command-line argument still points at the report itself.
The result's `partialFingerprints.configforge/v1` hashes the rule, key and artifact
with FNV-1a, without the line or column. Moving a setting inside the same file
does not change that identity.

When `doctor lint` reads a report marked `"predicted": true`, it switches off
CFD007, CFD008 and CFD018: file permissions, the production profile and reads by
the running program are not evidence a prediction can supply. The other rules
run normally. Doctor names each disabled rule once, in SARIF invocation
notifications or as a note in text and Markdown. Severity overrides do not
re-enable these rules on a predicted report.

---

## 12. Foreign Ecosystem Adapters

There is a strong temptation to make Doctor ecosystem-independent by reimplementing
the precedence rules of Viper, Spring, dotenv and others. **This should be refused.**
It is the same trap as maintaining hand-curated hardware compatibility data: knowledge
that is not published in structured form, that goes stale with every upstream release,
and that one person cannot maintain across ten ecosystems.

The sustainable position is that **Doctor owns the report format, not the resolution
logic.** Each ecosystem supplies its own origin data and a thin adapter converts it.

| Ecosystem | Native origin source | Adapter effort |
| --------- | -------------------- | -------------- |
| ConfigForge | native report | none |
| .NET | `ConfigurationRoot.GetDebugView()` | built: `configforge doctor import-dotnet`; winners only |
| Spring Boot | `/actuator/env`, origin-tracked | built: `configforge doctor import-spring` |
| Git config | `git config --list --show-origin --show-scope` | built: `configforge doctor import-git` |
| systemd | `systemd-analyze cat-config`, `systemctl cat` | built: `configforge doctor import-systemd` |
| Go / viper | none available | requires a helper in the host application |
| dotenv | file parse only, no precedence | partial; presence and origin only |

Adapters that cannot supply origins produce presence-only reports, and Doctor says
which rules it is unable to run rather than reporting a clean result.

**The git adapter, as built.**

```text
git config --list --show-origin --show-scope | configforge doctor import-git > git.json
configforge doctor lint git.json
```

Git publishes everything this needs, so the adapter decides only how to write it down,
and goes through the library's own report writer so the result cannot drift from the
schema. Four decisions, each written where it is made:

* precedence is git's documented order - command, worktree, local, global, system - and
  within one scope the later line wins, which is ConfigForge's rule too.
* a multi-valued key such as `remote.origin.fetch` looks in this output exactly like a key
  set twice and overridden. It is recorded as git printed it. Git gives no line numbers,
  so CFD001 - the one rule that would call the earlier occurrence a mistake - cannot
  fire on it.
* a key a report cannot carry, such as one with a URL in its subsection, is left out and
  counted on stderr rather than rewritten into a spelling that could collide with
  another.
* the report is value-blind unless `--full`: git configuration carries credentials more
  often than it looks.

**The Spring Boot adapter, as built.**

```text
curl -s localhost:8080/actuator/env | configforge doctor import-spring > app.json
```

Spring publishes the sources in the order it consults them, and an origin for most
properties. The adapter writes that order down as precedence, Spring's first active
profile as the report's, and `class path resource [application.properties] - 3:13` as
`application.properties:3:13`. Two decisions differ from git's:

* a name a report key cannot carry - `SERVER_PORT` from the environment, before Spring's
  relaxed binding has made it `server.port` - is left out and counted, not re-spelled.
  The binding is Spring's rule, and re-spelling it here is the reimplementation this
  section refuses.
* what is secret is Spring's sanitiser's decision. A value it masked (`******`) is
  sensitive, and on the command line CFD007 reports it; what it did not mask, it
  already exposed. Redacting every key, as the git adapter does, would make every
  command-line property a secret to CFD007.

**The .NET adapter, as built.**

```text
Console.Write(((IConfigurationRoot)config).GetDebugView());   // in the program
... | configforge doctor import-dotnet > app.json
```

`GetDebugView()` prints each key with the provider that won it, and nothing about the
providers that lost. So the report has one candidate a key, and the rules that need a
chain - CFD001, CFD010 - have nothing to say about it. Keys are lowered, .NET's being
case-insensitive, and `:` becomes `.`. A provider's name is the parenthesised group that
ends the line, counted from the right, because `(Optional)` is part of one. Each
provider's kind is its own type - `commandline`, `environment`, `json` - rather than
Doctor's `cli`: the report is value-blind unless `--full`, every key in it sensitive,
and CFD007 would otherwise call every command-line key a secret. What a blind .NET
report is for is `configforge doctor diff` of two environments, by digest.

**The systemd adapter, as built.**

```text
systemd-analyze cat-config systemd/journald.conf | configforge doctor import-systemd > journald.json
systemctl cat nginx.service | configforge doctor import-systemd > nginx.json
```

Both commands print every file systemd reads, the main one and then each drop-in, in
the order systemd applies them, each under a `# /path` header. That order is the
precedence: each file is a source ranked above the one before it, and within a file the
later line wins. The files are printed whole, so a place is `path:line` counted from the
header, and CFD001 fires on a key set twice in one file - as CFD010 does on a drop-in
that wins nothing. `[Journal] Storage` is `journal.storage`. List keys (`ExecStart=`)
accumulate in systemd and an empty assignment resets them; the adapter records the last
assignment as the winner and does not reimplement which keys are lists. A `# /...` line
is a header only at the start or after a blank line, as both commands print it. Blind
unless `--full`: `Environment=` carries credentials.

---

## 12a. Replay Is Not a Doctor Feature

Doctor reads reports to compare them. The library reads reports to *become* them. These
are different capabilities over one artifact, and keeping them separate matters:

* Doctor never needs values and should default to value-blind operation.
* Replay needs values and therefore handles a credential-bearing file.

A report produced for Doctor should be value-blind. A report produced for replay is
produced deliberately, used immediately and deleted. Conflating the two would mean either
crippling replay or routinely writing secrets into CI artifacts.

---

## 13. Non-Goals

* Resolving configuration itself, outside of reading reports. A report of files
  that no program has run is made by `configforge gen check --report` and carries
  `"predicted": true`; Doctor judges it without the observed-only rules (D-214, D-215).
* Storing secrets, or requiring access to them.
* Reimplementing any other library's precedence rules.
* Editing configuration. Doctor reports; it does not fix.
* A hosted service, a dashboard, or drift alerting.
* Replaying reports. That is a library capability, not a Doctor command.
* Kubernetes-specific behaviour.

---

## 14. Roadmap

Doctor depends on exactly one library deliverable: the provenance report artifact from
Phase 1. It can start any time after that.

```text
D-Phase 1   report reader, dump, explain, diff, CFD001–CFD003
D-Phase 2   full rule catalogue, baseline, severity configuration
D-Phase 3   SARIF output, CI templates, emit hook in the library
D-Phase 4   foreign adapters: .NET, Spring, git config, systemd (built)
D-Phase 5   history and blame over a sequence of reports (built)
D-Phase 6   default drift between two reports, CFD017 (built)
D-Phase 7   keys set and never read, from read coverage, CFD018 (built)
```

Estimated size if the library already emits reports: 1500–2500 lines, three to four
weeks. The expensive part, provenance, lives in the library and is paid for there.

---

## 15. Honest Positioning

Doctor does not generate revenue and is not expected to. `conftest`, `kubeconform` and
`dotenv-linter` are all free and all widely used, and the one company that built a
business in the adjacent manifest-policy space was acquired and its product eventually
discontinued. Treating that category as a revenue bet would be reading the evidence
backwards.

Doctor is worth building for different reasons, and they are the reasons this whole
ecosystem exists:

**It makes the library worth adopting.** "A C++ config library" competes with a dozen
good free options. "The config library that tells you why your production value is
what it is, and catches it in CI" is a distinct proposition.

**It is the demonstrable artifact.** A library is read; a tool is run. CFD001 firing on
someone's real repository and revealing a file they have been editing for months with
no effect is a more convincing argument than any README.

**It validates the design cheaply.** If the provenance model is wrong, Doctor will
fail to express a rule, and that failure surfaces in weeks rather than after the ABI
is frozen.

**It closes the loop on repeated code.** The recurring work being removed is not only
parsing and precedence. It is also the debugging session that happens every time a
deployment behaves unexpectedly and someone adds print statements to find out where a
value came from. Doctor removes that session from every future project, which is the
same goal the library has, applied one layer up.
