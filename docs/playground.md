# Playground

The library, compiled to WebAssembly and running in this page: change any
field and see which source a value comes from, what it beat, and where each
one is written. Nothing you type leaves the page.

<form id="play" class="play" onsubmit="return false">
<label>The contract, a JSON Schema
<textarea id="play-schema" rows="16" spellcheck="false">
{
  "type": "object",
  "properties": {
    "server": {
      "type": "object",
      "properties": {
        "port": { "type": "integer", "default": 8080, "minimum": 1, "maximum": 65535 },
        "host": { "type": "string", "default": "127.0.0.1" }
      }
    },
    "db": {
      "type": "object",
      "properties": { "password": { "type": "string", "writeOnly": true } }
    }
  }
}</textarea></label>
<label>The file's name, whose extension is its format
<input id="play-name" value="app.toml" spellcheck="false"></label>
<label>The file
<textarea id="play-file" rows="6" spellcheck="false">
[server]
port = 9443
host = "0.0.0.0"
</textarea></label>
<label>The environment, one variable a line
<textarea id="play-env" rows="3" spellcheck="false">
APP_SERVER__PORT=7001
APP_DB__PASSWORD=correct-horse
</textarea></label>
<label>The command line, one argument a line
<textarea id="play-args" rows="2" spellcheck="false">
--server.port=7000
</textarea></label>
<label>The key to explain; empty for all of them
<input id="play-key" value="" spellcheck="false"></label>
</form>

<pre id="play-out" class="play-out" aria-live="polite">The playground is built with the site and needs JavaScript.</pre>

<small id="play-version"></small>

<script type="module" src="play.js"></script>

Things to try:

- `port = 99999` in the file, and then the environment's line gone too: a
  wrong value is refused with its place, not replaced by a default.
- `prot = 9443` in the file: the key is unknown, and the nearest one is named.
- `app.yaml`, `app.json`, `app.ini` or `app.hcl` as the name, with a file to
  match.

In a program these are five calls: `cf_builder_schema`,
`cf_builder_document` (or `cf_builder_file`), `cf_builder_env`,
`cf_builder_cli` and `cf_explain`. The page's own are in
`playground/playground.c`. [Start here](start/c.md) builds the same in C.
