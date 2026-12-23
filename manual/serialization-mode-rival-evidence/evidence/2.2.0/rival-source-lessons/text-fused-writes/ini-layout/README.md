# INI writer placement vs reader regression

Pins: dev 72997647786e7c564c66969ecfda284769f41b8c, release 2.1.0 33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b, same previously measured fused INI/TOML writer patches. Experiments differ only in placement of the INI writer helper or alignment of the unchanged INI reader. These are scratch changes, not product decisions. EPYC 9V74 x86-64, GCC/G++ 14.2 static Release, one CPU and randomized A/A with 2 independent seed sets. Stdout conversion via actual front + codec split and temporary output file; no fsync. Reader harness produces an equivalent sorted owned key/int view. No hardware cache counters or cross-platform conclusions here.

| Variant | Code change relative to existing fused writer | GCC ini_decode bytes | Address modulo 64 in CLI | Normalized instructions vs dev |
| --- | --- | ---: | ---: | --- |
| dev | no fused writer | 4765 | 0 | equal |
| inline | same fused writer as last round | 4813 | 16 | differ |
| noinline | GCC lab noinline/noclone on writer helper only | 4781 | 48 | differ |
| split | same helper in separate translation unit | 4797 | 32 | differ |
| layout | original inline writer, 64-byte alignment on decoder only | 4765 | 0 | equal |

Normalized `objdump` result ignores address-valued displacements, not a whole-object byte-equality claim. It shows writer changes perturb emitted decoder code without changing source. Restoring the original normalized instruction body and alignment in the CLI does not, by itself, reproducibly restore timings, so neither code alignment nor cache is established as the sole cause.

## Results

1,575 randomized process observations, 270 exact complete-output comparisons against dev (including A/A and release): reads and writers plus actual CLI stdout/stderr. Additionally 64 complete count-only/clipped-capacity transcript comparisons and 40 status/stdout/stderr controls (including errors, nested sections, and duplicate keys) all matched. Ordinary configured 2 KiB frame gate passed. CLI linked text was +760 B for fused pair and all its placement variants; no credible whole-process RSS improvement. The corresponding release is a history point, not the only candidate gate.

Paired 16k-long-key CPU percentage relative to each seed/control trial's dev (negative is lower):

| Variant | Read, series 1 / 2 | Write, series 1 / 2 | CLI convert, series 1 / 2 |
| --- | ---: | ---: | ---: |
| A/A | +3.0 / +0.9 | +6.0 / -4.7 | +3.2 / -13.2 |
| Inline | +5.0 / +3.3 | -61.7 / -58.9 | -10.9 / -17.2 |
| Noinline | -1.3 / +2.0 | -60.9 / -62.0 | -14.4 / -4.3 |
| Split | -0.3 / +5.3 | -58.8 / -61.4 | -15.1 / -13.5 |
| Layout | -2.7 / +5.7 | -60.4 / -57.3 | -10.5 / +0.2 |

Noinline most consistently preserves the long-key writer gain with large reads near the quiet control; it is **not ready**: at 4,096 keys the first seed series median read is +14.6% (A/A -2.1%), second +2.7% (A/A -0.2%); 4,096-key CLI convert was also inconsistent. No variant earns a universal baseline or merge. Next: arrange an isolated writer path while retaining an unchanged reader translation unit and address/control matching; compare on native ARM/another compiler rather than adding compulsory alignment flags from one x86 VM. Do not repeat these exact variants unchanged.

## Reproduce

Use cf pinned to parent evidence branch, securely fetch pinned dev and release into that checkout, pinned SimpleIni 4.28 (2b09bcb4fe08e8677b023f31bed1259ee076ee05), toml++ 3.4.0 (30172438cee64926dc41fdd9c11fb3ba5b2ba9de), RapidJSON reader (297637bc0a0f00dc504dbc1a47ebdaa577f8ae19) as in prior panel. Run bash build.sh, bash link.sh, python3 code.py, python3 run.py and python3 diagnostics.py. Both driver sources remain pinned in previous evidence. Concatenate raw-* CSV fragments in lexical order, with only the first containing a header.

