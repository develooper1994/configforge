# What it is good for

Each scene is a problem, what you type, and what comes back. The output is from
real runs. `configforge` is the command line tool; the rest is the library in a
program of yours.

| The moment | What ends it |
| --- | --- |
| "It works on my machine. Why is the port 9000 *there*?" | [One flag names the winner](#why-is-it-that-value) |
| "Somebody pasted the log, and the password was in it." | [A secret is never shown](#a-password-that-cannot-leak) |
| "One letter wrong in the file, and we looked for two hours." | [The typo is named](#the-typo-that-cost-two-hours) |
| "Change the setting, but do not restart." | [Reload that takes itself back](#change-it-while-it-runs) |
| "Forty servers. One of them is different. Which?" | [One line of SQL](#which-server-is-different) |
| "Rename the host in every file and keep the comments." | [`UPDATE` on YAML](#change-forty-files-keep-the-comments) |
| "Our diff is three hundred lines of white space." | [Git compares values](#a-diff-that-shows-what-changed) |

## In your program

### Why is it that value?

A file says one thing, a variable another, and somebody typed a flag. Ask the
program ([`why.c`](https://github.com/develooper1994/configforge/blob/main/examples/readme/why.c), the whole of it is one screen):

```text
$ MYAPP_SERVER_PORT=9000 ./why --cf.explain=server.port
server.port = 9000  (int)
  env         9000                  selected   MYAPP_SERVER_PORT
  app.toml    8000                  shadowed   app.toml:4:8
  default     8080                  shadowed
  cli         not present
```

### A password that cannot leak

Mark the key once, `CF_SENSITIVE`. From then on you may ask where it came from,
and never what it is. Forgot to? A text named `password`, `token` or `api_key` is
hidden all the same:

```text
$ ./app --cf.explain=db.password
db.password = <sensitive>  (text)
  app.toml    <sensitive>           selected   app.toml:2:12
```

A name that is one letter off, `pasword`, is hidden too, and a wrong value is
refused without being quoted: `db.pin: wrong type`. Say that only the
environment may set it, and the one somebody committed to a file is refused and
pointed at:

```text
  file        <sensitive>           rejected: policy: 'db.password' may only be set from env   secrets.ini:3:1
```

Its memory is wiped when the configuration is freed. Docker, Kubernetes and systemd secrets are read
from their directories, and one value in a public file may be encrypted, with a
cipher of yours ([Guide, Secrets](Guide.md#9-secrets)). What it is not: a store
of secrets. When you do want to see one, `cf_explain_revealed` shows it, and then
it is yours to answer for.

### The typo that cost two hours

```text
$ configforge gen check --all --schema app.schema.json app.yaml
app.yaml:2:6: error: unknown key 'lgo'; did you mean 'log'?
app.yaml:1:7: error: port: 99999 is outside 1..65535
```

Put that line in CI. The same schema writes the code that reads the file, in C,
C++, Rust or Python, the man page, and the completion of your shell
(`configforge gen --lang`).

### The file that was never there

The server runs on defaults, because its file was never copied, and nobody knows.
One line says how loud that is:

```c
cf_builder_missing(b, "app.yaml", CF_LOG_WARN); /* or CF_LOG_ERROR: do not start */
```

`'app.yaml' is not there` is then in the program's own log. A password that nobody gave
can be asked for instead: `cf_builder_ask`, or `Builder().ask(getpass.getpass)`.

### Change it while it runs

`examples/c/live.c` is a gateway that takes a new file without stopping. A port
waits for the restart it needs, a broken edit is refused and the old
settings go on, and one that made things worse is taken back:

```text
3. reload refused: limit.per_minute: "lots" is not a valid int
serving on :8080, log info, 60 requests a minute
4. reload on probation: swapped
rolled back: errors doubled
```

### On a chip, with no files and no heap

The configuration is resolved when you build, and the device reads 424 bytes in
place. It still says which line of which file a value came from
(`examples/c/embedded.c`):

```text
radio.channel = 11  (int)
  firmware    11                    selected   release.ini:2:1
  default     1                     shadowed
```

### Only the files, please

A program that reads and writes documents and has no settings links
`configforge_serialize` alone: every format, one set of calls. Changing one value of a
file and no other byte is `cf_docedit.h` (`examples/ai/edit.c`).

## At the command line

### Which server is different?

```text
$ configforge query "SELECT name, min(port) AS least, max(port) AS most FROM t
    GROUP BY name HAVING min(port) <> max(port)" --source "t=hosts/*.yaml#services"
name  least  most
web   8080   9090
```

`SELECT file, ...` says in which file. A table of SQLite or PostgreSQL joins in
like any file: does the port in the YAML match the inventory?

```text
$ configforge query "SELECT s.name, s.port, d.port AS inventory FROM s JOIN d ON d.name = s.name
    WHERE s.port <> d.port" --source "s=app.yaml#services,d=sqlite:inventory.db/servers"
```

### Change forty files, keep the comments

```sh
for f in hosts/*.yaml; do
  configforge query "UPDATE s SET url = replace(url, 'old.local', 'new.local')" --source "s=$f#services" --write
done
```

Leave out `--write` and it only says what would change.

### A diff that shows what changed

```sh
echo '*.toml diff=cf' >> .gitattributes
git config diff.cf.textconv "configforge codec textconv"
```

Now `git diff` of a file that was also formatted again shows the one value:

```text
-server.port	int	8000
+server.port	int	9000
```

### A question your program asks every time

Write it as SQL once, and let the tool write the C. The program has no SQLite
in it and no SQL to inject into, and on a small file it is about 25 times
faster than going through one:

```sh
configforge query "SELECT name, port FROM s WHERE port > 8000" \
  --source "s=app.yaml#services" --emit-c big_ports > big_ports.h
```

`big_ports(&doc, each_row, ctx, &err)` calls `each_row` for every row
([Tools.md](Tools.md#--emit-c)).

### Ask a log a question

No import, no database:

```text
$ configforge query "SELECT path, count(*) AS n, max(ms) AS slowest FROM t
    WHERE level = 'error' GROUP BY path ORDER BY n DESC" --source "t=app.jsonl#rows"
path    n    slowest
/login  176  897
/x      166  895
/api    139  898
```

### The rest of the tools, a line each

| You want to | Type |
| --- | --- |
| send a file to somebody without the password | `configforge redact app.yaml --mask /db/password` |
| put production's settings over the common ones | `configforge combine base.yaml prod.yaml --to yaml --on-conflict last` |
| see how two files differ, whatever their format | `configforge diff dev.json prod.yaml` |
| take out one value and nothing else | `configforge select app.toml --keep /server/port` |
| set one value from a script | `configforge codec set app.yaml services.0.port 8181` |
| check a thousand files on every core | `configforge codec check --jobs 0 *.json` |
| mend a broken file: a missing comma, `True` from Python, tabs in YAML | `configforge codec repair app.json` |
| mend JSON typed by hand: a comma too many, comments, single quotes | `configforge convert broken.json --as json5 --to json` |
| lay JSON out to be read | `configforge codec format app.json` |
| tidy a file and keep its comments | `configforge codec format app.yaml --keep-comments --write` |
| open a document as a database | `configforge convert app.json --to sql --out app.sql` |
| know which file a setting of Git came from | `git config --list --show-origin --show-scope \| configforge doctor import-git > git.json`, then `configforge doctor explain git.json user.name` |
| find what differs between running copies | `configforge doctor drift a.json b.json c.json` |

## Where to begin

1. **Today, with no code:** the diff of Git, and one `query` over files you have.
2. **This week:** a schema and `gen check` in CI. It is the scene that pays first.
3. **In the next program you write:** `examples/c/settings.c`, which fills your own
   struct, with `--cf.explain` from the first day.

And when not to: one small JSON file wants a small JSON library, a document that
is to get another shape wants jq, and millions of rows want a database (`query`
takes 100,000 rows of a source).
