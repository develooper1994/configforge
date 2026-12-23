# Retired compact, numeric and CBOR study branches

The original tips and full histories are retained by bench-history. The current development versions landed through separate commits; this archive does not merge any older variant into dev.

Historical plans may mention the deleted names. To recreate one locally, fetch bench-history and run `git branch <former-name> <original-tip>`.

| Study | Former branch | Original tip | Current dev lineage | PR history |
|---|---|---|---|---|
| Compact JSON and print benchmark | `claude/P-11b` | [f6813e12](https://github.com/develooper1994/configforge/tree/f6813e12a36cf1bc696d01baca8c0d35f36f84b4) | [8c153424](https://github.com/develooper1994/configforge/commit/8c153424a86da0251b78d933d18a4e14526c35be) | #163 |
| Compact text writers | `claude/P-11c` | [8496e4d2](https://github.com/develooper1994/configforge/tree/8496e4d27078fc01e753eabda13894ef6f37d67b) | [0deb3196](https://github.com/develooper1994/configforge/commit/0deb3196ee2c37eb07d0d80a4629782cbfe0d7a0) | #164 |
| Real number conversion performance | `claude/P-7` | [e13be8cc](https://github.com/develooper1994/configforge/tree/e13be8cc3e3086c77c827a15d5087b8ecb89b9b6) | [7f200b00](https://github.com/develooper1994/configforge/commit/7f200b00d031d6cb55933a1bc40090b5ce006a84) | #238 closed unmerged |
| Eight-digit lanes experiment | `claude/P-16` | [24f4b3b2](https://github.com/develooper1994/configforge/tree/24f4b3b2213445fdb65bdc115ef7fc15e082d7f4) | [ee13d740](https://github.com/develooper1994/configforge/commit/ee13d7401ac5a294f229d7aca3fd62add13aeaca) | #239 closed unmerged |
| Historical CBOR differential comparison | `claude/K-4c` | [7825c623](https://github.com/develooper1994/configforge/tree/7825c62340e0861fa94c4cb9cd53b53e4e841277) | [09a43c14](https://github.com/develooper1994/configforge/commit/09a43c140276a1ebb29b5e16e0a840446ee4d175) | #303 |

The K-4c CBOR test source and expected-difference table match #303 byte for byte. The old branch also carries changelog and plan edits; its full source snapshot preserves those without changing current documentation.
