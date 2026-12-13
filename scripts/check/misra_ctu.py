"""Prepare the Cppcheck 2.19 MISRA addon with a narrow Rule 5.9 CTU fix.

Use the analyzer's own addon lookup. Fail if the installed addon is not
the reviewed source; do not silently fall back to a different baseline.
The installed files are not modified.
"""

import argparse
import hashlib
import shutil
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

ADDON_SHA256 = "a60f5d8a3212cb84a31af98c5ea40e18ae44927b3cf7a8ee8fe003a6d31b4327"
LOOKUP = "looking for addon '"
INTERNAL = """                    if summary_type == 'MisraInternalIdentifiers':
                        for s in summary_data:
                            if s['name'] in all_internal_identifiers:
                                if not s['inlinefunc'] or s['file'] != all_internal_identifiers[s['name']]['file']:
                                    self.reportError(Location(s), 5, 9)
                                    self.reportError(Location(all_internal_identifiers[s['name']]), 5, 9)
                            all_internal_identifiers[s['name']] = s
"""
INTERNAL_FIXED = """                    if summary_type == 'MisraInternalIdentifiers':
                        for s in summary_data:
                            name = s['name']
                            tu = s.get('translation_unit')
                            key = (tu, os.path.normcase(os.path.realpath(s['file'])),
                                   s['line'], s['column'], name)
                            if not tu or key not in seen_internal_identifiers:
                                previous = unique_internal_identifiers.get(name)
                                if previous is not None and (not s['inlinefunc'] or s['file'] != previous['file']):
                                    self.reportError(Location(s), 5, 9)
                                    self.reportError(Location(previous), 5, 9)
                                unique_internal_identifiers[name] = s
                                if tu:
                                    seen_internal_identifiers.add(key)
                            # Keep the original representative selection for other rules.
                            all_internal_identifiers[name] = s
"""


def replace_once(source, old, new):
    if source.count(old) != 1:
        raise ValueError("unexpected Cppcheck MISRA addon source")
    return source.replace(old, new, 1)


def fix(source):
    source = replace_once(
        source,
        "        data = cppcheckdata.parsedump(dumpfile)\n        typeBits['CHAR']",
        """        data = cppcheckdata.parsedump(dumpfile)
        # The dump's first file is the root translation unit, not the build target.
        self._ctu_translation_unit = (
            os.path.normcase(os.path.realpath(data.files[0])) if data.files else None)
        typeBits['CHAR']""",
    )
    source = replace_once(
        source,
        "        cppcheckdata.reportSummary(dumpfile, 'MisraInternalIdentifiers', internal_identifiers)",
        """        for entry in internal_identifiers:
            entry['translation_unit'] = self._ctu_translation_unit
        cppcheckdata.reportSummary(dumpfile, 'MisraInternalIdentifiers', internal_identifiers)""",
    )
    source = replace_once(
        source,
        "        all_internal_identifiers = {}\n",
        """        all_internal_identifiers = {}
        seen_internal_identifiers = set()
        unique_internal_identifiers = {}
""",
    )
    return replace_once(source, INTERNAL, INTERNAL_FIXED)


def locate(cppcheck, work):
    probe = work / "lookup.c"
    probe.write_text("int main(void) { return 0; }\n", encoding="ascii")
    result = subprocess.run(
        [str(cppcheck), "--debug-lookup=addon", "--addon=misra", "--quiet", probe.name],
        cwd=work,
        capture_output=True,
        text=True,
        check=True,
    )
    for line in result.stdout.splitlines():
        if line.startswith(LOOKUP) and line.endswith("'"):
            path = work / line[len(LOOKUP) : -1]
            if path.name == "misra.py" and path.is_file():
                return path.resolve()
    raise ValueError("Cppcheck did not identify the installed misra.py")


def prepare(cppcheck, work):
    work.mkdir(parents=True, exist_ok=True)
    # A warm build already contains the derived misra.py. Never let lookup
    # select that copy ahead of the installed addon.
    with TemporaryDirectory(dir=work) as lookup_dir:
        installed = locate(cppcheck, Path(lookup_dir))
    source = installed.read_text(encoding="utf-8")
    if hashlib.sha256(source.encode()).hexdigest() != ADDON_SHA256:
        raise ValueError(f"unreviewed Cppcheck MISRA addon: {installed}")
    for name in ("cppcheckdata.py", "misra_9.py"):
        shutil.copyfile(installed.with_name(name), work / name)
    target = work / "misra.py"
    with target.open("w", encoding="utf-8", newline="\n") as output:
        output.write(fix(source))
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cppcheck", type=Path)
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    try:
        print(prepare(args.cppcheck.resolve(), args.work.resolve()))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"misra_ctu: {error}\n")


if __name__ == "__main__":
    main()
