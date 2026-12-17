# Original-input crossover

The follow-up's initial +6.63% to +7.26% for tiny compact INI did not
reproduce in a longer, randomized comparison on the **same** six
tiny compact fixtures, with their original seeds (174217, 851999,
949327). There are 1,944 process CPU observations: 81 shuffled rounds
per fixture, with two processes of the baseline, one original #299
candidate and one narrower variant per round.

[INI results](exact-crossover.log) for the unchanged #299 candidate:
+1.26%, -2.91%, and effectively 0%; paired A/A: -0.20%, -1.18%, +0.81%.
All six fixture outputs match across three builds. TOML results are
mixed. See [raw samples](ini-exact-crossover.csv) and
[the harness](exact_crossover.py). Run the latter after the original
[follow-up](follow_up.py) creates the same fixtures. No speed claim is
supported. The earlier CLI timing signal by itself is not a demonstrated
regression. Preserve the current-base CI and size-budget review before any
adoption.
