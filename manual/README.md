# Manual benchmark archive

Historical snapshots: not current CI numbers. Original files are preserved byte-for-byte. Numbers from different workloads, revisions, or hardware are not directly comparable. For reproduction, use each report’s instructions and the recorded source revision.

Automated CI continues to own `runs/`. This archive does not enable or copy any workflows.

| Collection | Source commit | Evidence directories | Files |
|---|---|---:|---:|
| [2.1.0-size-evidence](2.1.0-size-evidence/) | [89e093e0](https://github.com/develooper1994/configforge/commit/89e093e00bbc8ec52108ba79eff183ca7682001f) | 7 | 377 |
| [ini-toml-shared-writer](ini-toml-shared-writer/) | [a0a62a2c](https://github.com/develooper1994/configforge/commit/a0a62a2ca7010603f72bbdfc90e5d2d29dbbcd7c) | 1 | 4 |
| [ini-toml-shared-writer-evidence](ini-toml-shared-writer-evidence/) | [ce8c95d2](https://github.com/develooper1994/configforge/commit/ce8c95d2ebee349c389de430fe27815b4b2aac16) | 1 | 13 |
| [json-check-current-evidence](json-check-current-evidence/) | [88ea550b](https://github.com/develooper1994/configforge/commit/88ea550b92989882f60a44a74b5e029d42f55bbc) | 2 | 9 |
| [json-reading-modes-comparison](json-reading-modes-comparison/) | [0ac382d4](https://github.com/develooper1994/configforge/commit/0ac382d4b64c78758bbdc7b1efca8b672d8f52fa) | 2 | 19 |
| [json-reading-modes-pilot](json-reading-modes-pilot/) | [41a0fb0c](https://github.com/develooper1994/configforge/commit/41a0fb0c56e1fddb72972002d94d3fdbb68e7300) | 1 | 5 |
| [libyaml-format-modes-evidence](libyaml-format-modes-evidence/) | [f81292eb](https://github.com/develooper1994/configforge/commit/f81292ebc53816698c71760d953984e1da6fe17d) | 1 | 17 |
| [native-json-reading-modes-hybrid](native-json-reading-modes-hybrid/) | [e87b5f03](https://github.com/develooper1994/configforge/commit/e87b5f03b37e99d6fc01eda3be13d090a2ead8b1) | 4 | 19 |
| [native-json-reading-modes-pilot](native-json-reading-modes-pilot/) | [03e0b4eb](https://github.com/develooper1994/configforge/commit/03e0b4eb9ef14c7e390786a3fcb309891f5131e6) | 1 | 6 |
| [project-wide-optimization-pass](project-wide-optimization-pass/) | [7ad55bba](https://github.com/develooper1994/configforge/commit/7ad55bbaf7dbe381030dc80152906860621d50e5) | 1 | 34 |
| [serialization-mode-rival-evidence](serialization-mode-rival-evidence/) | [e2e1dde2](https://github.com/develooper1994/configforge/commit/e2e1dde221306345495573e633b2537cfb4b8e20) | 4 | 299 |
| [shared-interpolation-literal-runs](shared-interpolation-literal-runs/) | [8f0ea5d9](https://github.com/develooper1994/configforge/commit/8f0ea5d908a9df1418b254a5c4c56e456168f40f) | 1 | 7 |
| [struct-layout-research](struct-layout-research/) | [704223c9](https://github.com/develooper1994/configforge/commit/704223c9f975104d3b053a3f3d0cb5e667743a0b) | 2 | 37 |
| [yaml-mode-rival-evidence](yaml-mode-rival-evidence/) | [e9e3364f](https://github.com/develooper1994/configforge/commit/e9e3364ff5edfadcbae17e9cb5784262faedd0c0) | 1 | 6 |

[Historical 2.1.0 release rehearsal recipes](release-rehearsals/2.1.0/README.md) are archived separately from benchmark measurements.

- [v2.1.0 strict-preset rehearsal](release-rehearsals/2.1.0/strict-preset/README.md)
- [MinGW stack diagnosis](mingw-stack-diagnosis/README.md)

[Consolidated codec and performance experiments](codec-experiments/README.md): full, pinned original source snapshots.

[Compact writing, numeric and CBOR snapshots](compact-numeric-cbor/README.md): original tips of superseded branches and current dev lineage.

[Historical verification and release studies](verification-history/README.md): original snapshots and their landed counterparts.
