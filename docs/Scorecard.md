# OpenSSF Scorecard review

Public result: **7.0/10**, 2026-12-08 04:28 UTC, commit
`c6f6657a32ba1ffd155f07edef5e6ab8089b4d57`. See the
[OpenSSF result](https://api.scorecard.dev/projects/github.com/develooper1994/configforge)
or run `python3 scripts/work/scorecard.py` for the latest published result.
This is the tool's assessment of that snapshot, not a certification.

| Check | Score | Status | Where and why |
| --- | ---: | --- | --- |
| Binary-Artifacts | 10 | Met in result | Scorecard found no disallowed binaries in the snapshot. |
| Branch-Protection | 3 | Waits on maintainer | GitHub rules and the check's ability to see them; P-15-m. |
| CI-Tests | 10 | Met in result | The seven merged PRs observed by Scorecard had CI. The regular checks are in the [CI workflow](https://github.com/develooper1994/configforge/blob/main/.github/workflows/ci.yml). |
| CII-Best-Practices | 0 | Waits on maintainer | No OpenSSF Best Practices badge submission was detected; P-15-m. |
| Code-Review | 0 | Waits on maintainer | Scorecard saw no approved change sets in the 27 it sampled; P-15-m. |
| Dangerous-Workflow | 10 | Met in result | Scorecard found no dangerous patterns in the snapshot; the repository also checks workflow permissions. |
| Dependency-Update-Tool | 10 | Met | [Dependabot](https://github.com/develooper1994/configforge/blob/main/.github/dependabot.yml) tracks Actions, Cargo and the fuzzer's Docker image. |
| Fuzzing | 10 | Met | The [ClusterFuzzLite workflow](https://github.com/develooper1994/configforge/blob/main/.github/workflows/cflite.yml) defines the repository's fuzzing jobs. |
| License | 10 | Met | [LICENSE](https://github.com/develooper1994/configforge/blob/main/LICENSE) records the license. |
| Maintained | 0 | Waits on project history | Scorecard flagged the project's age, not a fixable file; P-15-m. |
| Packaging | 10 | Met | The [release workflow](https://github.com/develooper1994/configforge/blob/main/.github/workflows/release.yml) builds and publishes release packages. This does not verify publication to any particular registry. |
| Pinned-Dependencies | 10 | Met in result | Scorecard found dependencies pinned; the repository also audits fetches with `gate.fetches`. |
| SAST | 10 | Met | [CodeQL](https://github.com/develooper1994/configforge/blob/main/.github/workflows/codeql.yml) and ordinary static-analysis jobs are configured. |
| Security-Policy | 10 | Met | [SECURITY.md](https://github.com/develooper1994/configforge/blob/main/SECURITY.md) gives a private contact route and expected response times. |
| Signed-Releases | 0 | Changed here; awaits a future release | Scorecard did not detect signatures or provenance and flagged release immutability in its sample. [The tag-only workflow change](https://github.com/develooper1994/configforge/commit/d5d7a98a5645add81106987da7b2548eb789038d) includes the checksum manifest among the attested assets. No change to old releases or repository settings, and no new score claimed. |
| Token-Permissions | 10 | Met | Workflows declare permissions; `gate.permissions` checks the repository policy. |
| Vulnerabilities | 10 | Met in result | The published scan reported zero; it is not a guarantee of absence. |
| Contributors | 3 | Not a repository-file change | Scorecard counted one contributing organization. This is a historical measurement. |

## What the maintainer sets

P-15-m covers branch rules, independent review and the Best Practices badge.
The age-based Maintained result can change as the project ages. Release
immutability is a GitHub setting, not a repository-file fix. This review
does not change any of these settings, retrospectively relabel a release
or publish one.
