// The playground's library through the page's own shim, under Node (G-8).
//
//   node scripts/check/playground_node.mjs playground.wasm

import fs from "node:fs";
import { load } from "../../docs/playground/shim.js";

const library = await load(fs.readFileSync(process.argv[2]));
const page = fs.readFileSync(
    new URL("../../docs/playground.md", import.meta.url), "utf8");

// What the page opens with, read out of the page.
const area = (name) =>
    page.match(new RegExp(`id="play-${name}"[^>]*>\\n?([^<]*)<`))[1];
const q = {
    schema: area("schema"), name: "app.toml", file: area("file"),
    env: area("env"), args: area("args"), key: "",
};

let failed = 0;
function has(answer, ...want) {
    for (const w of want) {
        if (!answer.includes(w)) {
            console.log(`no "${w}" in:\n${answer}`);
            failed += 1;
        }
    }
}

has(library.explain(q), "server.port = 7000", "APP_SERVER__PORT", "app.toml:2:",
    "server.host = \"0.0.0.0\"", "db.password = <sensitive");
if (library.explain(q).includes("correct-horse")) {
    console.log("a secret is shown");
    failed += 1;
}
// The things the page says to try.
const file = "[server]\nport = 99999\n";
has(library.explain({ ...q, file, env: "", args: "" }), "refused: server.port: 99999");
has(library.explain({ ...q, file: "[server]\nprot = 9443\n" }), "server.prot",
    "server.port");
has(library.explain({ ...q, name: "app.yaml", file: "server:\n  port: 1\n", key: "server.port" }),
    "app.yaml:2:");
has(library.explain({ ...q, name: "app.hcl", file: "server {\n  port = 2\n}\n", key: "server.port" }),
    "app.hcl:2:");
has(library.explain({ ...q, name: "app.zzz" }), "app.zzz");
// Memory that grows moves; the answers after it are still whole.
const long = "[server]\n" + "# ".padEnd(3000000, "x") + "\nport = 3\n";
has(library.explain({ ...q, file: long, key: "server.port" }), "app.toml:3:");
has(library.explain(q), "server.port = 7000");

console.log(`playground ${library.version()} in WebAssembly: ${failed ? "failed" : "ok"}`);
process.exitCode = failed ? 1 : 0;
