| Option | What goes | Code it saves (test-arch, `-Os`) | Code it saves (Cortex-M4, soft float, `-Os`) |
| ------ | --------- | ------------------------------: | -----------------------------------------: |
| `CF_Z` | a codec | 0.2 KB | 0.4 KB |

Leaving out TOML, EMIT, REAL, REPORT, IMAGE, INI, DOTENV and DIR together takes the library from 4 KB to 3 KB.
