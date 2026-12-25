// The playground's page: its fields into the library, its answer onto the page.

import { load } from "./shim.js";

const field = (name) => document.getElementById("play-" + name);
const out = field("out");

try {
    const got = await fetch(new URL("configforge.wasm", import.meta.url));
    if (!got.ok) {
        throw new Error("no configforge.wasm");
    }
    const library = await load(await got.arrayBuffer());
    const run = () => {
        const q = {};
        for (const name of ["schema", "name", "file", "env", "args", "key"]) {
            q[name] = field(name).value;
        }
        out.textContent = library.explain(q);
    };
    document.getElementById("play").addEventListener("input", run);
    field("version").textContent = "ConfigForge " + library.version();
    run();
} catch (e) {
    out.textContent = "The playground is built with the site; this copy was "
        + "built without it. (" + e.message + ")";
}
