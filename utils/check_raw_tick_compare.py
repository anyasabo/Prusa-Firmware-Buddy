#!/usr/bin/env python3
"""Fails if code compares a tick counter with <, >, <= or >=.

ticks_ms(), millis() and the other tick counters are uint32_t. They wrap to 0 each 2^32 ticks
(49.7 days for a millisecond counter, 71.6 minutes for a microsecond counter). A comparison such as
"ticks_ms() >= start + timeout" or "deadline > ticks_ms()" is wrong near the wrap: the sum wraps
first, or the counter wraps first. Then a timeout occurs at once, or it does not occur for 49.7 days.

Compare the elapsed time instead. Unsigned subtraction is correct across the wrap:

- "ticks_ms() - start >= timeout"
- "ticks_diff(deadline, ticks_ms()) > 0" (timing.h)
- "ELAPSED(millis(), deadline)" or "PENDING(millis(), deadline)" (Marlin, millis_t.h)

The check finds a tick call with a comparison operator directly before or after it, also through a
cast or a "+ N" sum on its left side. It does not find a comparison of a variable that holds a tick
value, for example "last + period > now" where now is a tick value. A line where the comparison is
correct can opt out with a "// raw-tick-compare-allowed: REASON" comment.

Usage: python3 utils/check_raw_tick_compare.py [REPO_ROOT]
"""

import os
import pathlib
import re
import subprocess
import sys

SOURCE_DIRS = ("src", "include", "lib/Marlin/Marlin/src", "lib/WUI")
# Vendored code (lib/sbom.yml).
SKIP_DIRS = ("lib/WUI/mdns", "lib/WUI/sntp")
SOURCE_SUFFIXES = {".c", ".cpp", ".h", ".hpp"}

MARKER = "raw-tick-compare-allowed"

TICK = (
    r"(?:\b\w+::)?\b(?:(?:last_)?ticks_(?:ms|us)|_?millis|micros|HAL_GetTick|xTaskGetTickCount"
    r"|osKernelSysTick|osKernelGetTickCount)\(\)")
# clang-format puts spaces around a binary operator, and none before the '>' of a template.
OPERATOR = r"(?:<|>)=?"
# ticks_s() is not in the list: it wraps after 136 years.
CAST = r"static_cast<[\w:]+>\(\s*" + TICK + r"\s*\)"
# A "+ N" sum can come between the call and the operator.
TICK_LEFT = re.compile(r"(?:" + CAST + r"|" + TICK +
                       r")(?:\s*\+\s*[\w:]+)?\s+" + OPERATOR + r"\s")
# "x > ticks_ms() - start" is a correct form.
TICK_RIGHT = re.compile(r"\s" + OPERATOR + r"\s+\(?\s*" + TICK + r"(?!\s*-)")
COMMENT = re.compile(r"//.*$")


def raw_compares(text: str) -> list[tuple[int, str]]:
    """Returns (line, code) for each line that compares a tick call with <, >, <= or >=."""
    found = []
    for number, line in enumerate(text.splitlines(), start=1):
        comment = COMMENT.search(line)
        if comment and MARKER in comment.group():
            continue
        code = COMMENT.sub("", line)
        if TICK_LEFT.search(code) or TICK_RIGHT.search(code):
            found.append((number, code.strip()))
    return found


def git_env() -> dict[str, str]:
    """The environment without the variables that point git at another repository."""
    return {
        k: v
        for k, v in os.environ.items()
        if k not in ("GIT_DIR", "GIT_INDEX_FILE", "GIT_WORK_TREE")
    }


def find_problems(root: pathlib.Path) -> list[str]:
    """Returns "path:line: code" for each raw tick comparison."""
    problems = []
    # Only the files that git tracks, as forbid_libc_assert.py does. A git hook sets GIT_DIR and
    # GIT_INDEX_FILE. Without them, git finds the repository of root.
    tracked = subprocess.run(["git", "ls-files", "-z", "--", *SOURCE_DIRS],
                             cwd=root,
                             env=git_env(),
                             capture_output=True,
                             text=True,
                             check=True).stdout.split("\0")
    checked = 0
    for rel in sorted(tracked):
        path = root / rel
        if path.suffix not in SOURCE_SUFFIXES or not path.is_file():
            continue
        if rel.startswith(SKIP_DIRS):
            continue
        checked += 1
        text = path.read_text(encoding="utf-8", errors="replace")
        for line, code in raw_compares(text):
            problems.append(f"{rel}:{line}: {code}")
    if checked == 0:
        # A wrong root must not pass.
        raise LookupError(
            f"{root}: no tracked source file in {', '.join(SOURCE_DIRS)}")
    return problems


def default_root(cwd: pathlib.Path) -> pathlib.Path:
    """The top of the repository of cwd. From a subdirectory, the paths of SOURCE_DIRS match no file."""
    top = subprocess.run(["git", "rev-parse", "--show-toplevel"],
                         cwd=cwd,
                         env=git_env(),
                         capture_output=True,
                         text=True,
                         check=True).stdout.strip()
    return pathlib.Path(top).resolve()


def main() -> int:
    try:
        root = pathlib.Path(sys.argv[1]) if len(
            sys.argv) > 1 else default_root(pathlib.Path.cwd())
        problems = find_problems(root)
    except subprocess.CalledProcessError as e:
        print(f"{' '.join(e.cmd)}: {e.stderr.strip()}")
        return 2
    except LookupError as e:
        print(e)
        return 2
    for item in problems:
        print(
            f"{item}: a tick counter wraps each 2^32 ticks, so this comparison is wrong near the "
            f"wrap. Compare the unsigned elapsed time: ticks_ms() - start >= timeout. If the "
            f"comparison is correct, add the comment // {MARKER}: REASON")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
