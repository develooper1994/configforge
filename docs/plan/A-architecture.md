# The layers

The design of the project's layers, decided together on 2026-11-19 so that a
card that builds one does not have to design it. A card follows it and does not
reopen it; only the maintainer changes it. The cards that built the layers are
in [Done.md](Done.md). The text of each decision is its own page, and a later
decision may amend it (the index in [Decisions](../Decisions.md) says which):

| Decision | What it decides |
| -------- | --------------- |
| [D-100](../decisions/D-100.md) | One directory per component under `lib/`, and what may use what |
| [D-101](../decisions/D-101.md) | `lanes`, the vector library |
| [D-102](../decisions/D-102.md) | One copy of each text and number helper |
| [D-103](../decisions/D-103.md) | Reading what is almost a format: composed codecs |
| [D-104](../decisions/D-104.md) | Work moved to build time, in layers |
| [D-105](../decisions/D-105.md) | Build profiles by name |
| [D-106](../decisions/D-106.md) | A newer C only where a file needs it, and said so |
| [D-107](../decisions/D-107.md) | One refusal, the same in every format |
| [D-108](../decisions/D-108.md) | Every text is UTF-8 inside; another encoding only by name |

One rule of D-105 is only here: the file of `CF_PROFILE_FILE` and the shipped
profiles are read as data, one `set(...)` a line, and a build directory keeps
the profile it was configured with.
