# Development handoff: XML profiling and first rejected probe

This resumes development after the shared-format comparison pass. In the
flat text XML pilot the strongest measured comparator was pugixml 1.16,
but it builds a DOM and the result is not a full XML feature ranking.
This experiment changes ConfigForge only, not the rival or the corpus.

The shipped-path baseline uses two Expat passes so repeated siblings and
ConfigForge rules are known before emitting events. One bounded experiment
returned early from first-pass character-data classification once the
current element's text flag was already set. The byte-exact shared outputs
for all six seeds/cases remained identical. Host Release, replacement
compiled from the same flags and inserted in the **same** archive position,
13 shuffled paired runs per case, AMD EPYC 9V74 / x86-64 Debian 13 /
GCC 14.2.0. Positive CPU deltas are slower. Medians range from −0.92%
to +2.66%; one escaped case shows −0.91%, but the other does not confirm
it and one large case regresses. **Reject this as a general default.**
No source change was merged.

Separate gprof samples identify the XML name/slot index and text emission
as more relevant for the escaped workload (`xml_slot_of` about 21% and
`xml_emit_text` about 18% of sampled instrumented self time). The profiler
does not include the internals of the dynamically linked Expat library and
has small sample counts; these percentages are directional, not shares of
end-to-end wall time. In the plain case sink allocation/materialization
also appeared prominently. Prioritize measuring fewer name index probes
and the repeated-sibling mechanism without changing ordering or errors,
not another micro-tweak to the whitespace callback. Keep this failed
experiment to avoid spending another turn rediscovering it.

Raw [probe results](xml-probe.jsonl), [plain profile](xml-plain.profile.txt)
and [escaped profile](xml-escaped.profile.txt). Reproduce after the XML
rival pilot has built ConfigForge and emitted both XML fixture seeds:
`taskset -c 6 python3 xml-probe.py /work/xml-rival-pilot /tmp/xml-probe`.
The script runs only ordinary accepted fixtures; it is not a replacement
for differential conformance, cross-target correctness, or release CI.
