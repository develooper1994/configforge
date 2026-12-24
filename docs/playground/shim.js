// What the library asks of WASI preview 1, for a page: no files, no
// environment, no arguments (G-8, D-162). A call this library does not need
// here answers "not supported" and the library says so in its own words.

const EBADF = 8;
const ENOSYS = 52;

// The imports of `module`; memory() is the instance's, once it has one.
export function imports(module, memory) {
    const view = () => new DataView(memory().buffer);
    const have = {
        environ_sizes_get(count, size) {
            view().setUint32(count, 0, true);
            view().setUint32(size, 0, true);
            return 0;
        },
        environ_get: () => 0,
        clock_time_get(id, precision, at) {
            view().setBigUint64(at, BigInt(Date.now()) * 1000000n, true);
            return 0;
        },
        random_get(at, n) {
            crypto.getRandomValues(new Uint8Array(memory().buffer, at, n));
            return 0;
        },
        fd_prestat_get: () => EBADF, // no directory was opened for it
        proc_exit(code) {
            throw new Error("the library ended with " + code);
        },
    };
    const given = {};
    for (const { module: from, name } of WebAssembly.Module.imports(module)) {
        given[from] = given[from] || {};
        given[from][name] = have[name] || (() => ENOSYS);
    }
    return given;
}

// The library of `bytes`: version() and explain({schema, name, file, env,
// args, key}), each a string.
export async function load(bytes) {
    const module = await WebAssembly.compile(bytes);
    let instance = null;
    instance = await WebAssembly.instantiate(
        module, imports(module, () => instance.exports.memory));
    const x = instance.exports;
    x._initialize();

    const put = (text) => {
        // A NUL would end the text early; it is shown as U+FFFD.
        const from = new TextEncoder().encode(text.replaceAll("\0", "\uFFFD"));
        const at = x.cf_play_alloc(from.length + 1);
        if (at === 0) {
            throw new Error("out of memory");
        }
        const to = new Uint8Array(x.memory.buffer, at, from.length + 1);
        to.set(from);
        to[from.length] = 0;
        return at;
    };
    const get = (at) => {
        const all = new Uint8Array(x.memory.buffer, at);
        return new TextDecoder().decode(all.subarray(0, all.indexOf(0)));
    };
    return {
        version: () => get(x.cf_play_version()),
        explain(q) {
            const at = [q.schema, q.name, q.file, q.env, q.args, q.key].map(put);
            const answer = get(x.cf_play_explain(...at));
            at.forEach(x.cf_play_free);
            return answer;
        },
    };
}
