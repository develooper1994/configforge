# C - document Edit commands

These cards implement the [Edit design](../research/codec-edit-commands.md), in the release sequence it proposes. The candidate Edit slice is not an existing release gate. Open cards are eligible only after their needs are done. Parked cards do not block any release. No source code is changed by this card set.

For implementation, run the repository's ACCEPT workflow, including a failure-before-fix test for each new behavior. Format and regenerate affected maps and references. Compare outputs, status and diagnostics without logging values; use native measurements for performance. Do not change installed library ABI for CLI-only work.

<a id="c-40"></a>
## C-40 - Shared outer-document paths and Edit plans

* **id**: C-40
* **goal**: Add a private document edit-planning layer for typed paths, format checks and nonmutating preview. No public command.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: nothing
* **size**: medium
* **version**: 2.4.0
* **status**: done (12923f5f)
* **decided**: Existing codec readers and writers remain the only format implementation. Paths use slash-delimited segments with escaped slash and tilde; stop traversal at a scalar and report the full path. Plans contain paths, source locations, formats and destinations, never values by default. Reuse current whole-file replacement; no new public ABI. Select the outer-only path once before parsing.
* **files**: tools/codec/CMakeLists.txt, tools/codec/edit_plan.c, tools/codec/edit_plan.h, codec tests, docs/Roadmap.md
* **steps**: Start with failing tests for path escape, root, scalar traversal and preview without writes. Factor format checks from convert without changing its CLI or output. Build the private plan and run legacy codec tests.
* **accept**: Codec and unit tests pass; snapshot stderr/stdout and exit status for legacy convert and verify a preview touches no destination. Run ACCEPT as documented in the plan.
* **stop if**: An exported symbol appears; existing convert behavior changes.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.

<a id="c-41"></a>
## C-41 - Combine typed documents with explicit conflict policy

* **id**: C-41
* **goal**: Add flat combine under the Edit help category with the existing codecs.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: C-40
* **size**: medium
* **version**: 2.4.0
* **status**: done (12923f5f)
* **decided**: Merge tables recursively in input order; identical typed values deduplicate, arrays compare as ordered values, and unlike types conflict. Default --on-conflict error; first and last apply only to conflicts. Format comes from --to then output extension. Refuse output loss, malformed input and implicit overwrite. Report N=0 on stderr once. No inner scanning.
* **files**: tools/codec/codec.c, tools/codec/CMakeLists.txt, tools/codec/combine.c, tools/configforge, codec tests, CHANGELOG.md, docs/Roadmap.md
* **steps**: First fail a mixed-format case and a conflict-preserves-destination case. Add handler and shared plan preview, then expose flat dispatch and Edit help. Keep codec convert unchanged.
* **accept**: Mixed JSON/TOML/YAML fixtures, typed equality, recursive merge, all three policies, deterministic order, unavailable writer, no output loss, N=0 status and dry-run with no writes pass. Run ACCEPT as documented in the plan.
* **stop if**: A destination changes after a validation failure, or diagnostics disclose values by default.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.

<a id="c-42"></a>
## C-42 - Split outer documents by typed path and destination format

* **id**: C-42
* **goal**: Add flat split under Edit with per-part formats and explicit handling of the remainder.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: C-41
* **size**: medium
* **version**: 2.4.0
* **status**: done (12923f5f)
* **decided**: Use repeated --part with a path and destination; explicit per-part format wins, then destination extension, then source format when there is no extension. Preserve selected root paths and require --rest for unselected data. Reject path overlap, duplicate destination, source collision and unrepresentable output during preflight. Stage outputs before publishing; no multi-file atomic guarantee. Show N=0 once on stderr.
* **files**: tools/codec/codec.c, tools/codec/CMakeLists.txt, tools/codec/split.c, tools/configforge, codec tests, CHANGELOG.md, docs/Roadmap.md
* **steps**: First fail round-trip, remainder and invalid destination fixtures. Add selection and staging to the shared plan. Give dry-run the same validation and no writes.
* **accept**: Mixed-format outputs, defaults, invalid paths, overlaps, missing remainder, destination failures and equal split-to-combine round-trip pass. No traversal into text. Run ACCEPT as documented in the plan.
* **stop if**: A value disappears silently, or help claims multi-file atomicity.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.

<a id="c-43"></a>
## C-43 - Measure Edit round trips without changing release semantics

* **id**: C-43
* **goal**: Record native Edit timing and memory evidence before tuning.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: C-42
* **size**: small
* **version**: 2.4.0
* **status**: done (12923f5f)
* **decided**: Compare same input and exact output, including stderr and exit status; record version, compiler, hardware, seeds, CPU, wall time, peak RSS, temporary disk and final size. Use repeated small, many-small, and large inputs with a control pair. Do not add a release blocker.
* **files**: scripts/bench, evidence, docs/Performance.md
* **steps**: Run correctness before timing. Record both costs and wins against the first shipped Edit implementation and legacy convert where the operation is equivalent.
* **accept**: Publish reproducible commands and raw samples with memory and disk metrics; no claims from incomparable paths. Run ACCEPT as documented in the plan.
* **stop if**: Output differs or environment and confounders are unknown.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.

<a id="c-44"></a>
## C-44 - Patch typed values using a previewable ordered change list

* **id**: C-44
* **goal**: Add set, remove and move as a typed patch transaction for one document.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: C-42
* **size**: medium
* **version**: 2.5.0
* **status**: done (46fd0446)
* **decided**: Evaluate complete ordered changes before publication and report operation index and path on failure. No in-place mutation of source unless explicitly requested; keep exact previous destination on failed validation. Avoid public ABI change; no promise to preserve comments and layout.
* **files**: tools/codec/codec.c, tools/codec/CMakeLists.txt, tools/codec/patch.c, codec tests, CHANGELOG.md, docs/Roadmap.md
* **steps**: First fail ordered move and failure-unchanged fixtures. Implement typed operations against the shared paths and render the same plan in dry-run.
* **accept**: All-or-nothing validation, set/remove/move order, text path rejection, invalid destination and preview with no raw values pass. Run ACCEPT as documented in the plan.
* **stop if**: A failed step leaves a partial output.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.

<a id="c-45"></a>
## C-45 - Save explicit user aliases without a shell

* **id**: C-45
* **goal**: Add alias set/list/remove for built-in commands in user-level configuration.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: C-42
* **size**: medium
* **version**: 2.5.0
* **status**: done (39b5fa01)
* **decided**: Store an argument vector; no shell, command substitution, chaining, built-in shadowing or cwd-derived alias file. Append invocation arguments and fail conflicting singleton options. Keep argv handling native to the existing dispatcher.
* **files**: tools/configforge, CLI tests, CHANGELOG.md, docs/Roadmap.md
* **steps**: First fail alias shadowing and argv literal fixtures. Store and read aliases from the user-controlled location. Wire dispatch and reject forbidden forms.
* **accept**: A saved alias round-trips, spaces stay literal, collisions are rejected, and a repository file cannot define or alter user aliases. Run ACCEPT as documented in the plan.
* **stop if**: Dispatch expands shell syntax or reads alias definitions from input data.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.

<a id="c-46"></a>
## C-46 - Reuse split paths for selecting one document

* **id**: C-46
* **goal**: Specify select as a single-output projection using split's path engine.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: C-42
* **size**: small
* **version**: 2.6.0
* **status**: parked: promote only with a distinct user workflow
* **decided**: Keep requested native paths, preserving subtrees. No query language or automatic embedded scan. Add a public command only after a real workflow shows less friction than split.
  * **Decided when the card opened**: The workflow: a service gets its part of a shared document, which `split` does only when every other value goes somewhere too (D-267).
* **files**: tools/codec, codec tests, CHANGELOG.md, docs/Roadmap.md
* **steps**: Demonstrate the workflow using split first. Once unparked, first fail an exact projection fixture and implement the single-output route.
* **accept**: Selection, missing path, empty projection and unchanged source cases pass. Uses shared path plan. Run ACCEPT as documented in the plan.
* **stop if**: An independent parser or query language is needed.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.

<a id="c-47"></a>
## C-47 - Reuse patch operations for explicit redaction

* **id**: C-47
* **goal**: Specify safe publication copies with named removals and masks.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: C-44
* **size**: small
* **version**: 2.6.0
* **status**: parked: promote only with a distinct user workflow
* **decided**: Use explicit paths, keep original, fail missing paths, and omit masked values from all output except the intentionally saved replacement. No guessing secrets. Add a separate public command only after a real workflow.
  * **Decided when the card opened**: The workflow: a configuration goes into a bug report (D-267).
* **files**: tools/codec, codec tests, CHANGELOG.md, docs/Roadmap.md
* **steps**: Demonstrate it using patch. Once unparked, first fail a no-leak fixture including preview and error output.
* **accept**: Redaction fixtures confirm original unchanged and original values absent from diagnostics and shareable result. Run ACCEPT as documented in the plan.
* **stop if**: An unspecified field is modified or a removed value appears in diagnostics.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.

<a id="c-48"></a>
## C-48 - Explore explicit embedded documents with bounded depth

* **id**: C-48
* **goal**: Prototype explicit typed embedded boundaries shared across convert, combine and split. No automatic detection.
* **why**: This is a separately verifiable step in the Edit design; it preserves existing codec behavior for callers that do not opt in.
* **needs**: C-42
* **size**: large
* **version**: 2.6.0
* **status**: parked: needs a confirmed embedded-document workflow
* **decided**: Default N=0 with no extra scan. Opt in without depth uses N=1. Auto follows marked boundaries only; report effective depth, numeric bound and actual depth. Enforce cumulative decoded bytes, memory and document budgets. No external retrieval from any embedded format. Preserve representation unless promotion is requested. Ambiguous output envelopes require explicit target format.
  * **Decided when the card opened**: The workflow: a value in a ConfigMap, whose texts are an application's files (D-268). A path deeper than the depth is refused, not left closed: it was asked for.
* **files**: tools/codec, codec tests, docs/Formats.md, CHANGELOG.md, docs/Roadmap.md
* **steps**: After unpark, choose one real example and first fail the one-layer preservation test. Add measured bounded traversal, then validate an explicit five-format chain. No new default semantics.
* **accept**: N=0 no probes, N=1, explicit N, auto, limits, unchanged outputs on error, literal text parity and no default slowdown pass. Record native baseline and portability checks. Run ACCEPT as documented in the plan.
* **stop if**: There is no accepted use case, scanning reaches default, or a budget/format failure leaves partial output.
* **docs**: Keep the [Edit design](../research/codec-edit-commands.md) and the user help accurate; do not claim work that is still parked.
