# Repeat-free YAML alias budget: equivalence verification

Production baseline dev `40ad5c217251aca543c806502434610170dc1399`.
The candidate reuses the completed anchor's immutable scalar byte total.
It does not cache permission to emit: the cumulative event and byte
budgets, their check order, and source positions are unchanged. The depth
slot is reused only after closure. A redefinition restarts OPEN, and an
unrepresentable cached total takes the original path.

Paired native runs: built-in Release (GCC 14.2), libyaml 0.2.5 Debug
(Debian package 0.2.5-2), libfyaml 0.9.4 Release (upstream tag v0.9.4,
`cd5f869cb937d0e9db11073d64e8758a7a7c978a`). Paired QEMU user 10.0.13
runs: built-in Release, ARMv7 **32-bit little-endian** and PowerPC64
**64-bit big-endian**, using GCC 14.2 cross compilers. No emulated CPU-time
claims. This host's libyaml Release combination independently hit the
unchanged 2,048 B project stack gate: GCC measured its existing
`yaml_decode` frame at 2,064 B in both reference and candidate. The
libyaml functional comparison ran in Debug without raising the gate.

All 39 cases per lane (195 pairs total) agreed byte for byte in their
ordered event transcript, original locations and diagnostic fields,
including any events already emitted before a rejection. All five lanes
also passed the YAML unit suite, including the new repeated-redefinition
and byte-limit regression. The direct sink fixture distinguishes YAML's
own limit from a later flattener refusal: after caching a small definition,
a longer definition at the same name is accepted within budget and refused
at the same alias line once over budget. The sink's arena use was
identical in every pair. Backends are compared against their own
reference, not against each other. This does not prove absence of every
possible failure.

Native performance and Cachegrind pilot are recorded independently in
[research evidence](https://github.com/develooper1994/configforge/tree/704223c9f975104d3b053a3f3d0cb5e667743a0b/evidence/2.2.0/repeated-work/yaml-alias).
Neither hardware cache misses nor a YAML-wide speedup are claimed.

## Reproduction

Use sibling `base` and `git` checkouts (reference and candidate). Build
`configforge_serialize` and `test_yaml` with the intended YAML backend.
Compile `probe.c` as C89 against that build's staged include directory
and its static serialization library. On Linux use the math library and
the selected YAML backend library where applicable. Name the executables
`proof-builtin`, `proof-libyaml`, `proof-libfyaml`, `proof-armv7`,
and `proof-ppc64` in each checkout. ARMv7 and PowerPC64 probes use the
built-in backend and are statically cross-linked. Supply native
`qemu-arm` and `qemu-ppc64` wrappers or symlinks in the checkout parent.

`python3 verify.py /path/to/parent builtin libyaml libfyaml armv7 ppc64`
reruns every exact comparison. The flags for those builds are
`CF_WITH_YAML=ON`, `CF_YAML_BACKEND=<backend>`, and unchanged default
stack budget; the libyaml build uses `CMAKE_BUILD_TYPE=Debug`, others
Release.
