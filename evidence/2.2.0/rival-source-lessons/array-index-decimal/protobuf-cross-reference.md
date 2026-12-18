# Protobuf and TLV: existing project card

The requested Protobuf reader is already tracked as
[X-22](https://github.com/develooper1994/configforge/blob/08161c4b498bbd582dffb66a5bfc131476d82dfb/docs/plan/X-formats.md#x-22)
for 2.5.0, parked behind X-14. It is not implemented by this experiment
and does not need a duplicate card, branch or PR.

The [Protobuf wire format](https://protobuf.dev/programming-guides/encoding/)
uses field-number/type varint keys and several payload encodings, not
the existing ConfigForge TLV reader's caller-selected fixed tag/length
widths. The same length-delimited payload can be bytes, a string, an
embedded message, or packed values. Reuse the explicit codec/data
ownership model, bounded reading contracts and output events, not TLV
framing or text heuristics. X-22 requires an explicit FileDescriptorSet
and fully qualified message name, and starts as read-only and named-only.
As a first acceptance fixture, encode the same length-delimited bytes
under different declared field types and verify distinct, schema-driven
results against a pinned reference decoder. This is a design note, not
a change to the road map or a runtime adapter.
