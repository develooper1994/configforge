# Preserve the 2.1 options initializer in F-2b

Base: dev `08161c4b498bbd582dffb66a5bfc131476d82dfb`; previous PR #229
head: `d338297a6dbb9e63da782f6b50cceb4253ea522f`.

The 2.1 initializer had a single pointer argument and cleared its entire
options object. With the appended `writable` option, it cannot infer the
caller's allocation from that signature. The 2.1 symbol now initializes
exactly the original extent. New source calls keep their spelling and
pass the caller's size via the macro and sized entry point. The builder
only reads the appended field where that entire field fits. Default
options still mean read-only; an explicit write grant and the extension
guard are unchanged.

Verification: x86-64 Linux, GCC 14.2, Release, shared libraries. A C
consumer compiled against the v2.1.0 headers linked against the candidate
shared library: its 56-byte options extent, defaults, and adjacent
storage all remained correct. The include test exercises legacy and
sized initializers. All 13 targeted tests passed, including includes,
expressions, writefile, overrides, the settings example, symbol and ABI
gates, and amalgamation. Windows, macOS and 32-bit hosted evidence
remain pending; this is not a merge approval.
