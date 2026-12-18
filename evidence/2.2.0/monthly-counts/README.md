# Monthly counts: distinguish incomplete data from zero

Review of [#215](https://github.com/develooper1994/configforge/pull/215)
against dev `08161c4b498bbd582dffb66a5bfc131476d82dfb`.

GitHub's [traffic reference](https://docs.github.com/en/rest/metrics/traffic)
describes a rolling 14-day window. The output now labels the number of dates
returned for partial traffic sums and reports no returned dates as
not collected. A refusal for one metric does not discard the other.
Release downloads are a snapshot over assets still available, not a
calendar-month count.

GitHub's [search API](https://docs.github.com/en/rest/search/search#timeouts-and-incomplete-results)
can return a count from a timed-out search. The script now refuses incomplete
issue totals without appending a row. It does not retry automatically.

Local Python 3.12.16: `python3 -m unittest scripts/release/test_counts.py`,
11 pass, all offline with fake responses. Includes legitimate zero versus
no coverage, partially available metrics, and a failed search leaving the
document unchanged. No workflow dispatch or live traffic query was made.
The workflow's scheduling and permissions are unchanged; hosted CI and
independent review remain required.
