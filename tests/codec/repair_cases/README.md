# JSON repair fixtures

These pairs record intended documents for Q-18-m. The JSON files are strict
inputs. The comparison should check decoded values. A valid input such as
`unchanged.json` must also be returned byte for byte.

- Match each `.in` with the same basename ending in `.json` for the intended
  document. Python literals inside strings and typographic quotes inside
  ordinary JSON strings are part of the values.
- `truncated-array.in` requires `--truncated`. The suffix cannot be inferred
  from the input alone.
- Refuse `ambiguous-inline.in` and `truncated-string.in`, even with
  `--truncated`. The former could be two numbers or one mistyped number.
  The latter has a missing value, beyond a missing container delimiter.

For the planned YAML pass, `yaml-tab.in` has a single tab in the indentation.
The adjacent sibling fixes the intended indentation in `yaml-tab.yaml`.
