// What @bgotink/kdl, a reader of KDL 2 that passes the specification's own tests, makes
// of documents, mapped to a configuration as D-146 has it: the reference of
// tests/conformance/kdl_values.json.
//
// Not run by any check; the file it wrote is what conformance.py reads. To write it
// anew, in a directory where `npm install @bgotink/kdl@0.4.2` was run:
//
//   node kdl_dump.mjs < texts > kdl_values.json
//
// `texts` has a document a line, each a JSON string. With the argument "lines" the
// answer is one line a document: its values, "refused", or "model" for what a
// configuration has no place for.

import { readFileSync } from "node:fs";
import { createRequire } from "node:module";
import { pathToFileURL } from "node:url";

const here = createRequire(pathToFileURL(process.cwd() + "/"));
const { parse } = await import(pathToFileURL(here.resolve("@bgotink/kdl")).href);

class Model extends Error {}

// A number by what was written: with a point or an exponent it is a real, and an integer
// keeps the digits that JavaScript's one kind of number loses.
class Num {
  constructor(v, written) {
    const s = written.replaceAll("_", "").replace(/^\+/, "");
    const real = !/^-?0[xob]/.test(s) && /[.eE]/.test(s);
    this.text = JSON.stringify(v);
    if (real && /^-?\d+$/.test(this.text)) {
      this.text += ".0";
    } else if (!real && !Number.isSafeInteger(v)) {
      this.text = String(s[0] === "-" ? -BigInt(s.slice(1)) : BigInt(s));
    }
  }
}

function plain(value) {
  if (value.tag) {
    throw new Model("a type annotation");
  }
  const v = value.value;
  if (typeof v === "number" && !Number.isFinite(v)) {
    // A number too large for a double is no #inf, and is refused.
    if (!/^#/.test(value.representation ?? "#")) {
      throw new Model("a real out of range");
    }
    return Number.isNaN(v) ? "nan" : v > 0 ? "inf" : "-inf";
  }
  return typeof v === "number" ? new Num(v, value.representation ?? String(v)) : v;
}

function nodeValue(node) {
  if (node.tag) {
    throw new Model("a type annotation");
  }
  const args = [];
  const table = new Map();
  for (const entry of node.entries) {
    const v = plain(entry.value);
    if (entry.name === null) {
      args.push(v);
    } else {
      table.set(entry.name.name, v);
    }
  }
  const children = node.children ? tableOf(node.children) : new Map();
  if (args.length && (table.size || children.size)) {
    throw new Model("arguments with properties or children");
  }
  if (args.length) {
    return args.length === 1 ? args[0] : args;
  }
  for (const [k, v] of children) {
    if (table.has(k)) {
      throw new Model("a property and a child of one name");
    }
    table.set(k, v);
  }
  return table.size ? table : null;
}

function tableOf(doc) {
  const out = new Map();
  for (const node of doc.nodes) {
    out.set(node.name.name, nodeValue(node));
  }
  return out;
}

function text(v) {
  if (v instanceof Map) {
    return "{" + [...v].map(([k, x]) => JSON.stringify(k) + ": " + text(x)).join(", ") + "}";
  }
  if (v instanceof Num) {
    return v.text;
  }
  if (Array.isArray(v)) {
    return "[" + v.map(text).join(", ") + "]";
  }
  return JSON.stringify(v);
}

const docs = readFileSync(0, "utf8").split("\n").filter(Boolean).map((l) => JSON.parse(l));
const read = docs.map((d) => {
  try {
    return text(tableOf(parse(d)));
  } catch (e) {
    return e instanceof Model ? "model" : "refused";
  }
});
if (process.argv[2] === "lines") {
  process.stdout.write(read.map((l) => l + "\n").join(""));
} else {
  const rows = docs.map((d, i) => `  {"text": ${JSON.stringify(d)},\n   "values": ${read[i]}}`);
  process.stdout.write(
    '{"reader": "@bgotink/kdl 0.4.2, through scripts/check/kdl_dump.mjs",\n' +
      ` "documents": [\n${rows.join(",\n")}\n]}\n`);
}
