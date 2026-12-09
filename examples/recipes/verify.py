"""Run the editor and policy recipes against their checked-in examples."""

import json
import os
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from urllib.parse import unquote

HERE = Path(__file__).resolve().parent
TOOLS = {
    "yaml": ("yaml-language-server",),
    "taplo": ("taplo",),
    "jq": ("jq",),
    "conftest": ("jq", "conftest"),
}


def run(command, expected=0, input_text=None, cwd=HERE):
    result = subprocess.run(
        command,
        cwd=cwd,
        input=input_text,
        capture_output=True,
        text=True,
        encoding="utf-8",
        timeout=15,
        check=False,
    )
    if result.returncode != expected:
        raise RuntimeError(
            f"{command[0]}: expected exit {expected}, got {result.returncode}\n"
            f"{result.stdout}{result.stderr}"
        )
    return result.stdout, result.stderr


def check_taplo(exe):
    def check(command, cwd):
        run(command + ["app.toml"], cwd=cwd)
        out, err = run(command + ["bad.toml"], expected=1, cwd=cwd)
        if "integer" not in out + err or "eight" not in out + err:
            raise RuntimeError("Taplo did not diagnose the incorrect integer type")

    check([exe, "lint", "--no-auto-config"], HERE)
    # Verify the rule independently, without a directive that could mask it.
    with tempfile.TemporaryDirectory() as directory:
        cwd = Path(directory)
        for name in (".taplo.toml", "app.schema.json"):
            shutil.copyfile(HERE / name, cwd / name)
        for name in ("app.toml", "bad.toml"):
            content = (HERE / name).read_text(encoding="utf-8")
            (cwd / name).write_text(content.split("\n", 1)[1], encoding="utf-8")
        check([exe, "lint", "--config", ".taplo.toml"], cwd)


def make_input(gen, jq, source):
    report, _ = run(
        [gen, "check", "--schema", "app.schema.json", "--report", "-", source]
    )
    projected, _ = run([jq, "-f", "policy-input.jq"], input_text=report)
    keys = json.loads(projected)["keys"]
    if set(keys) != {"pool.min", "pool.max"}:
        raise RuntimeError("the projection should expose only the two pool keys")
    for key, line in (("pool.min", 3), ("pool.max", 4)):
        (candidate,) = keys[key]["candidates"]
        if candidate["_loc"] != f"{source}:{line}:7":
            raise RuntimeError(f"lost source location for {key}")
    return projected


def check_policy(gen, jq, exe):
    for source, status in (("app.toml", 0), ("policy-bad.toml", 1)):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "policy-input.json"
            path.write_text(make_input(gen, jq, source), encoding="utf-8")
            out, err = run([exe, "test", "--policy", "policy.rego", str(path)], status)
            if status == 1 and (
                f"{source}:4:7: pool.max must be at least pool.min" not in out + err
            ):
                raise RuntimeError(
                    "conftest did not report the expected labelled denial"
                )


def read_lsp(pipe, messages):
    try:
        while True:
            headers = {}
            for line in iter(pipe.readline, b""):
                if line == b"\r\n":
                    break
                name, value = line.decode("ascii").split(":", 1)
                headers[name.lower()] = value.strip()
            else:
                return
            message = pipe.read(int(headers["content-length"]))
            messages.put(json.loads(message))
    except (ValueError, KeyError) as exc:
        messages.put(exc)
    finally:
        messages.put(None)


def diagnostic_uri(uri):
    # Windows LSP implementations may escape or lowercase the drive letter.
    return unquote(uri).lower() if os.name == "nt" else unquote(uri)


def check_yaml(exe):
    messages = queue.Queue()
    with subprocess.Popen(
        [exe, "--stdio"],
        cwd=HERE,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
    ) as server:
        reader = threading.Thread(
            target=read_lsp, args=(server.stdout, messages), daemon=True
        )
        reader.start()

        def send(**fields):
            data = json.dumps({"jsonrpc": "2.0", **fields}).encode("utf-8")
            server.stdin.write(f"Content-Length: {len(data)}\r\n\r\n".encode("ascii"))
            server.stdin.write(data)
            server.stdin.flush()

        def receive():
            remaining = max(0, deadline - time.monotonic())
            try:
                message = messages.get(timeout=remaining)
            except queue.Empty as exc:
                raise RuntimeError("timed out waiting for YAML diagnostics") from exc
            if message is None or isinstance(message, Exception):
                raise RuntimeError(f"yaml-language-server terminated: {message}")
            if "id" in message and "method" in message:
                send(id=message["id"], result=None)
            return message

        deadline = time.monotonic() + 20
        try:
            send(
                id=1,
                method="initialize",
                params={
                    "processId": None,
                    "rootUri": HERE.as_uri(),
                    "capabilities": {},
                },
            )
            while True:
                message = receive()
                if message.get("id") == 1 and "method" not in message:
                    if "error" in message:
                        raise RuntimeError(message["error"])
                    break
            send(method="initialized", params={})
            send(
                method="workspace/didChangeConfiguration",
                params={"settings": {"yaml": {"schemaStore": {"enable": False}}}},
            )

            expected = {}
            for name, invalid in (("app.yaml", False), ("bad.yaml", True)):
                path = HERE / name
                expected[diagnostic_uri(path.as_uri())] = invalid
                send(
                    method="textDocument/didOpen",
                    params={
                        "textDocument": {
                            "uri": path.as_uri(),
                            "languageId": "yaml",
                            "version": 1,
                            "text": path.read_text(encoding="utf-8"),
                        }
                    },
                )
            while expected:
                message = receive()
                if message.get("method") != "textDocument/publishDiagnostics":
                    continue
                data = message["params"]
                uri = diagnostic_uri(data["uri"])
                if uri not in expected:
                    continue
                diagnostics = data["diagnostics"]
                if expected[uri]:
                    if not diagnostics:
                        continue
                    if not any(
                        "integer" in entry["message"].lower() for entry in diagnostics
                    ):
                        raise RuntimeError(
                            f"unexpected YAML diagnostics: {diagnostics}"
                        )
                elif diagnostics:
                    raise RuntimeError(f"valid YAML got diagnostics: {diagnostics}")
                del expected[uri]
        finally:
            server.terminate()
            try:
                server.wait(timeout=3)
            except subprocess.TimeoutExpired:
                server.kill()
                server.wait()


def main():
    test, gen = sys.argv[1:]
    tools = [shutil.which(name) for name in TOOLS[test]]
    missing = [name for name, path in zip(TOOLS[test], tools) if path is None]
    if missing:
        for name in missing:
            print(f"skipped: {name} not found")
        return 77
    if test == "yaml":
        check_yaml(tools[0])
    elif test == "taplo":
        check_taplo(tools[0])
    elif test == "jq":
        make_input(gen, tools[0], "app.toml")
    else:
        check_policy(gen, *tools)
    return 0


if __name__ == "__main__":
    sys.exit(main())
