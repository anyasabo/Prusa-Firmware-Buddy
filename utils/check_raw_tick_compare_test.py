"""Tests of check_raw_tick_compare.py. Run: python3 -m unittest utils/check_raw_tick_compare_test.py"""

import contextlib
import io
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).parent))

import check_raw_tick_compare as check  # noqa: E402

# Each line is wrong near the wrap of the counter.
RAW = """\
if (ticks_ms() >= start + timeout) {
return _millis() >= (lastUARTActivityMs + timeout);
return until_ms > ticks_ms();
if (millis() > timeout || planner.draining()) {
if (buffer_overflown && (reported + 5000U) < ticks_ms()) {
return freertos::millis() < deadline;
while (ticks_us() <= end_us) {
if (last_ticks_ms() > deadline) {
if (static_cast<uint32_t>(ticks_ms()) > deadline) {
if (ticks_ms() + 10 > deadline) {
while (osKernelGetTickCount() < end) {
if (osKernelSysTick() >= deadline) {
"""

CORRECT = """\
if (ticks_ms() - start >= timeout) {
if (ticks_diff(deadline, ticks_ms()) > 0) {
if (ELAPSED(millis(), timeout)) {
uint32_t now_us = static_cast<uint32_t>(ticks_us());
return (static_cast<uint64_t>(nonce)) << 32 | (static_cast<uint64_t>(ticks_s()));
if (timeout > ticks_ms() - start) {
// Do not write ticks_ms() >= start + timeout.
const auto now = ticks_ms();
if (last_ticks_ms() - start >= timeout) {
"""


class RawComparesTest(unittest.TestCase):

    def test_raw_comparisons_are_found(self):
        found = check.raw_compares(RAW)
        self.assertEqual([line for line, _ in found],
                         list(range(1,
                                    len(RAW.splitlines()) + 1)))

    def test_correct_forms_are_not_found(self):
        self.assertEqual(check.raw_compares(CORRECT), [])


class FindProblemsTest(unittest.TestCase):

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.tmp.name)
        (self.root / "src").mkdir()
        (self.root / "src" / "a.cpp"
         ).write_text("bool f() {\n    return until_ms > ticks_ms();\n}\n")
        (self.root / "lib/WUI/sntp").mkdir(parents=True)
        (self.root /
         "lib/WUI/sntp/sntp.c").write_text("if (millis() > t) {}\n")
        self.git("init", "-q")
        self.git("add", "-A")

    def git(self, *args):
        # In a git hook, GIT_DIR points at the real repository.
        subprocess.run(["git", *args],
                       cwd=self.root,
                       env=check.git_env(),
                       check=True)

    def tearDown(self):
        self.tmp.cleanup()

    def test_problem_has_path_and_line(self):
        self.assertEqual(check.find_problems(self.root),
                         ["src/a.cpp:2: return until_ms > ticks_ms();"])

    def test_marker_hides_the_site(self):
        (self.root / "src" / "a.cpp").write_text(
            "return until_ms > ticks_ms(); // raw-tick-compare-allowed: a reason\n"
        )
        self.assertEqual(check.find_problems(self.root), [])

    def test_marker_outside_a_comment_does_not_hide_the_site(self):
        code = 'return x > ticks_ms() && f("raw-tick-compare-allowed");'
        (self.root / "src" / "a.cpp").write_text(code + "\n")
        self.assertEqual(check.find_problems(self.root),
                         [f"src/a.cpp:1: {code}"])

    def test_include_dir_is_checked(self):
        (self.root / "include").mkdir()
        (self.root / "include" /
         "b.hpp").write_text("return x > ticks_ms();\n")
        self.git("add", "include/b.hpp")
        problems = check.find_problems(self.root)
        self.assertIn("include/b.hpp:1: return x > ticks_ms();", problems)

    def test_untracked_file_is_not_checked(self):
        (self.root / "src" /
         "untracked.cpp").write_text("return x > ticks_ms();\n")
        problems = check.find_problems(self.root)
        self.assertEqual(problems,
                         ["src/a.cpp:2: return until_ms > ticks_ms();"])

    def test_default_root_is_the_top_of_the_repository(self):
        (self.root / "utils").mkdir()
        self.assertEqual(check.default_root(self.root / "utils"),
                         self.root.resolve())

    def test_no_checked_file_is_an_error(self):
        (self.root / "utils").mkdir()
        with self.assertRaises(LookupError):
            check.find_problems(self.root / "utils")

    def test_main_from_a_subdirectory_checks_the_repository(self):
        out = io.StringIO()
        cwd = os.getcwd()
        argv = sys.argv
        try:
            os.chdir(self.root / "src")
            sys.argv = ["check_raw_tick_compare.py"]
            with contextlib.redirect_stdout(out):
                status = check.main()
        finally:
            os.chdir(cwd)
            sys.argv = argv
        self.assertEqual(status, 1)
        self.assertIn("src/a.cpp:2:", out.getvalue())


if __name__ == "__main__":
    unittest.main()
