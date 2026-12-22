"""The monthly count of downloads, traffic and issues (M-31).

    python3 counts.py [--repo OWNER/NAME] [--month YYYY-MM] [--traffic]
                      [--append docs/Maintaining.md]

Prints one Markdown row:

    | month | downloads to date | views | clones | issues opened | issues closed |

and, with --append, adds it under the document's "## Counts" table unless a
row for that month is already there.

Everything is read through `gh api`, with the CLI's own token; there is no
other dependency. CF_GH names another program to run in place of `gh` (the
tests' fake); a name ending in .py is run with this interpreter.

- Downloads are the sum of `download_count` over every asset of every
  release at collection time. This is a snapshot, not calendar-month
  downloads; deleted assets or irregular collection can distort deltas.
- Views and clones need a token that may administer the repository, which
  a workflow's GITHUB_TOKEN may not. They are asked for only with
  --traffic, and a refusal is written as "not collected" rather than
  failing the count. GitHub keeps the last 14 days, so the cells add up
  only returned dates and state their coverage. No records means
  "not collected", not zero.
- Issues are counted by search (pull requests left out): created in the
  month, and closed in the month. Refuse an incomplete search instead of
  appending a permanent row with an unverified total.

The month defaults to the one before today's, in UTC, which is the month a
run on the 2nd counts.
"""

import argparse
import calendar
import datetime
import json
import os
import re
import subprocess
import sys

NOT_COLLECTED = "not collected"
HEADING = "## Counts"


class Refused(Exception):
    """gh ran and the API refused the request."""


def gh_command():
    program = os.environ.get("CF_GH", "gh")
    if program.endswith(".py"):
        return [sys.executable, program]
    return [program]


def gh_api(path, *fields):
    command = [*gh_command(), "api", path]
    for field in fields:
        command += ["-f", field]
    if fields:
        command += ["-X", "GET"]
    done = subprocess.run(command, capture_output=True, text=True, check=False)
    if done.returncode != 0:
        raise Refused(done.stderr.strip() or f"gh exited {done.returncode}")
    return json.loads(done.stdout)


def previous_month(year, month):
    if month == 1:
        return f"{year - 1}-12"
    return f"{year}-{month - 1:02d}"


def month_range(month):
    year, number = (int(part) for part in month.split("-"))
    last = calendar.monthrange(year, number)[1]
    return f"{month}-01", f"{month}-{last:02d}"


def downloads(repo):
    total = 0
    page = 1
    while True:
        releases = gh_api(f"repos/{repo}/releases?per_page=100&page={page}")
        for release in releases:
            for asset in release.get("assets", []):
                total += int(asset.get("download_count", 0))
        if len(releases) < 100:
            return total
        page += 1


def traffic(repo, kind, month):
    data = gh_api(f"repos/{repo}/traffic/{kind}")
    first, last = month_range(month)
    per_day = {}
    for row in data[kind]:
        date = datetime.date.fromisoformat(row["timestamp"].split("T", 1)[0]).isoformat()
        if first <= date <= last:
            if date in per_day:
                raise ValueError(f"duplicate {kind} date: {date}")
            per_day[date] = int(row["count"])
    if not per_day:
        return NOT_COLLECTED
    total = sum(per_day.values())
    days = int(last[-2:])
    if len(per_day) < days:
        return f"{total} ({len(per_day)}/{days} days)"
    return str(total)


def issues(repo, which, month):
    first, last = month_range(month)
    found = gh_api("search/issues", f"q=repo:{repo} is:issue {which}:{first}..{last}")
    if found["incomplete_results"] is not False:
        raise Refused(f"incomplete issue search ({which}, {month})")
    return int(found["total_count"])


def row(repo, month, with_traffic):
    counters = {}
    for kind in ("views", "clones"):
        counters[kind] = NOT_COLLECTED
        if with_traffic:
            try:
                counters[kind] = traffic(repo, kind, month)
            except Refused as error:
                print(f"counts: traffic: {NOT_COLLECTED} ({kind}: {error})", file=sys.stderr)
    cells = [
        month,
        str(downloads(repo)),
        counters["views"],
        counters["clones"],
        str(issues(repo, "created", month)),
        str(issues(repo, "closed", month)),
    ]
    return "| " + " | ".join(cells) + " |"


def append(path, line, month):
    with open(path, encoding="utf-8") as f:
        lines = f.read().split("\n")
    try:
        start = lines.index(HEADING)
    except ValueError:
        raise ValueError(f"{path}: no '{HEADING}' heading") from None
    end = start + 1
    while end < len(lines) and not lines[end].startswith("## "):
        end += 1
    rows = [n for n in range(start + 1, end) if lines[n].startswith("|")]
    if not rows:
        raise ValueError(f"{path}: no table under '{HEADING}'")
    if any(lines[n].startswith(f"| {month} |") for n in rows):
        return False
    lines.insert(rows[-1] + 1, line)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    return True


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", "develooper1994/configforge"))
    parser.add_argument("--month", help="YYYY-MM; the month before today's by default")
    parser.add_argument("--traffic", action="store_true", help="ask for views and clones")
    parser.add_argument("--append", metavar="FILE", help="add the row under the file's Counts table")
    args = parser.parse_args(argv)

    if args.month is None:
        today = datetime.datetime.now(datetime.timezone.utc)
        args.month = previous_month(today.year, today.month)
    if not re.fullmatch(r"[0-9]{4}-(0[1-9]|1[0-2])", args.month):
        parser.error(f"--month: not YYYY-MM: {args.month}")
    try:
        line = row(args.repo, args.month, args.traffic)
        if args.append and not append(args.append, line, args.month):
            print(f"counts: {args.append} already has {args.month}", file=sys.stderr)
    except (OSError, Refused, ValueError, KeyError) as error:
        print(f"counts: {error}", file=sys.stderr)
        return 1
    print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
