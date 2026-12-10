# The serialization sources: what the readers write again

The readers in `lib/serialize/src/` each carried their own UTF-8 checks,
escape decoders, number readers, whitespace and comment loops, and line and
column counting. D-102 moved them into `lib/text` and `lib/numeric`; D-150
says that what is still written in more than one reader is measured here
first, so that a later change is kept only where it removes repeated code.

The table below lists, for each of the five kinds, where each copy is, its
length in lines (from `docs/Codemap.md`), the `lib/` function that does the
same, and a decision for X-20 to read: `move` (does what `lib/` does),
`keep` (differs on purpose) or `shared` (already one copy, a call into
`lib/`). It is written by `python3 scripts/generate/helpers.py` from
`scripts/generate/helpers.txt` and the Codemap, and `gate.helpers` fails when
it is stale or names a function the Codemap does not list. Do not edit it by
hand.

<!-- helpers:begin -->
| Kind | File | Function | Lines | In lib/ | Decision |
| --- | --- | --- | ---: | --- | --- |
| utf8 | `blob.c` | `cf_text_is_utf8` | 3 | `cf_text_utf8_valid` | shared (public name over the one validator) |
| utf8 | `json.c` | `js_put_cp` | 6 | `cf_text_utf8_encode` | shared |
| utf8 | `toml.c` | `toml_string` | 159 | `cf_text_utf8_decode` | shared (inline) |
| utf8 | `yaml_emit.c` | `yaml_quote` | 24 | `cf_text_utf8_decode` | shared (inline) |
| utf8 | `yamlparse.c` | `yp_put_cp` | 12 | `cf_text_utf8_encode` | shared |
| escape | `json.c` | `js_hex` | 14 | `cf_text_hex_value` | move (a loop of k hex digits) |
| escape | `json.c` | `js_escape` | 45 | `cf_text_esc_decode` | shared (the reader's own error mapping) |
| escape | `yamlparse.c` | `yp_escape` | 21 | `cf_text_esc_decode` | shared (the reader's own error mapping) |
| number | `json.c` | `js_number_value` | 26 | `cf_text_to_i64` | shared (with cf_text_to_f64) |
| number | `json.c` | `js_number` | 55 | - | keep (JSON's number grammar) |
| number | `toml.c` | `toml_digits` | 23 | `cf_text_hex_value` | keep (underscores between digits, TOML's grammar) |
| number | `toml.c` | `toml_fixed` | 13 | - | keep (fixed-width date and time digits) |
| number | `toml.c` | `toml_number` | 126 | `cf_text_to_i64` | keep (TOML's number grammar; converts with cf_text_to_f64) |
| number | `yaml.c` | `yaml_fy_version_ok` | 28 | - | keep (a library version, not a configuration number; inline) |
| space | `json.c` | `js_space` | 9 | `cf_text_skip` | shared |
| space | `toml.c` | `toml_blank` | 3 | `cf_text_blanks` | shared |
| space | `toml.c` | `toml_comment` | 6 | `cf_text_comment` | shared |
| space | `toml.c` | `toml_space_lines` | 6 | `cf_text_skip` | shared |
| space | `toml.c` | `toml_end_of_line` | 10 | `cf_text_blanks` | keep (TOML's rule: only a comment may follow) |
| space | `yamlparse.c` | `yp_blank` | 3 | `cf_text_blanks` | move (one-byte test, CF_BLANK_SPTAB) |
| space | `yamlparse.c` | `yp_blanks` | 3 | `cf_text_blanks` | shared |
| space | `yamlparse.c` | `yp_comment` | 30 | `cf_text_comment` | keep (a word at a time: the library's per-byte search costs far more) |
| space | `yamlparse.c` | `yp_skip` | 25 | `cf_text_skip` | keep (YAML's comment rule (a '#' after white space)) |
| space | `yamlparse.c` | `yp_line_rest` | 12 | `cf_text_eol` | keep (YAML's rule: nothing but a comment may follow) |
| space | `properties.c` | `prop_eol` | 3 | `cf_text_eol` | shared |
| space | `properties.c` | `prop_next_line` | 4 | `cf_text_break` | shared |
| line | `toml.c` | `toml_newline` | 9 | `cf_text_break` | shared (TOML's two-byte break) |
| line | `yamlparse.c` | `yp_eat_break` | 4 | `cf_text_break` | shared |
| line | `ini.c` | `ini_decode` | 237 | `cf_text_track_line` | shared (inline) |

| Kind | Copies | Lines in readers | Still to move |
| --- | ---: | ---: | ---: |
| utf8 | 5 | 204 | 0 |
| escape | 3 | 80 | 1 |
| number | 6 | 271 | 0 |
| space | 12 | 114 | 1 |
| line | 3 | 250 | 0 |
<!-- helpers:end -->
