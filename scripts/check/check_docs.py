"""Validate the rendered pages and searchable API before deployment."""

import json
import os
import re
import sys
from pathlib import Path


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: check_docs.py <site-directory>")
    site = Path(sys.argv[1])
    for name in (
        "index.html",
        "docs/Guide/index.html",
        "docs/API/index.html",
        "docs/Doctor/index.html",
        "CONTRIBUTING/index.html",
        "search.html",
        "docs/stylesheets/site.css",
        "LICENSE",
        "docs/playground/index.html",
        "docs/playground/play.js",
        "docs/playground/shim.js",
        # The workflow builds the playground's library before the pages.
        *(["docs/playground/configforge.wasm"] if os.getenv("CF_PLAYGROUND") else []),
    ):
        if not (site / name).is_file():
            raise SystemExit("docs: missing rendered file " + name)

    data = json.loads((site / "search/search_index.json").read_text(encoding="utf-8"))
    entries = data["docs"]
    locations = {entry["location"].split("#", 1)[0] for entry in entries}
    for location in ("", "docs/Guide/", "docs/API/", "docs/Doctor/"):
        if location not in locations:
            raise SystemExit("docs: page is not searchable: " + (location or "home"))
    api_text = " ".join(
        entry["title"] + " " + entry["text"]
        for entry in entries
        if entry["location"].split("#", 1)[0] == "docs/API/"
    )
    api_words = set(re.findall(r"[A-Za-z_0-9]+", api_text))
    for symbol in ("cf_emit", "cf_report", "cf_live"):
        if symbol not in api_words:
            raise SystemExit("docs: API search is missing " + symbol)
    print(f"docs: rendered pages and {len(entries)} search entries verified")


if __name__ == "__main__":
    main()
