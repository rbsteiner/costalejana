#!/usr/bin/env python3
"""Proves tests by mutation: each mutant must make the given tests fail.

Usage: scripts/mutate.py MUTATIONS_JSON TEST_SPEC [--preset NAME]

MUTATIONS_JSON is a list of {"name", "file", "old", "new"}: `file` is relative
to the repository root and must sit under src/, tools/ or tests/ (not the
approved references or fixtures); `old` must appear exactly once in it and is
replaced by `new`. TEST_SPEC is a Catch2 test spec, such as "[unit]" or "S3*".

For each mutation: apply it, build, run the tests, then restore the original
bytes, touch the file and rebuild, so the binary is the original again
(PROCESS.md, slice 1: a restored file older than its object file was not
recompiled). A build that fails is reported as such, never read as a kill; it
is not counted as a survivor either, since some mutants are meant to stop the
build (a static_assert). A test run that hangs past the timeout counts as
killed: a mutant can loop for ever.

Safety:
- Before any mutation the original must build and pass the same tests, or the
  results would mean nothing (PROCESS.md, slice 1).
- Every target file must have no uncommitted changes, so that whatever
  happens, `git checkout -- <file>` brings it back. Ctrl-C, SIGTERM and SIGHUP
  restore it; only SIGKILL cannot.
- Restores are atomic (temporary file, then rename), and a file changed by
  someone else while mutated is left alone with a warning.

Prints one line per mutation and exits with 1 if any mutant survived, the
original failed, or a mutation could not be applied. The mutations file is
trusted input: what it writes into src/, tools/ and tests/ is compiled and
run. The script itself runs no command taken from it.
"""
import argparse
import json
import os
import re
import signal
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
ALLOWED_ROOTS = ("src", "tools", "tests")
FORBIDDEN_ROOTS = (Path("tests/reference"), Path("tests/fixtures"))
BUILD_TIMEOUT_SECONDS = 1800
TEST_TIMEOUT_SECONDS = 600


class Interrupted(Exception):
    pass


def raise_interrupted(signum, _frame):
    raise Interrupted(f"signal {signum}")


def run_in_own_group(command, timeout):
    """Runs a command in its own process group and returns (exit code, output),
    or (None, "") on timeout. On a timeout or an interruption the whole group
    is killed, not only its first process: a compiler left running could
    write an object file of the mutant after the source was restored."""
    process = subprocess.Popen(command, cwd=REPO, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True, start_new_session=True)
    try:
        output, _ = process.communicate(timeout=timeout)
        return process.returncode, output
    except subprocess.TimeoutExpired:
        kill_group(process)
        return None, ""
    except BaseException:
        kill_group(process)
        raise


def kill_group(process):
    try:
        os.killpg(process.pid, signal.SIGKILL)
    except ProcessLookupError:
        pass
    process.wait()


def build(preset):
    code, output = run_in_own_group(["cmake", "--build", "--preset", preset],
                                    BUILD_TIMEOUT_SECONDS)
    if code is None:
        return False, f"error: build timed out after {BUILD_TIMEOUT_SECONDS} s"
    return code == 0, output


def run_tests(binary, spec):
    """Returns (passed, description)."""
    code, output = run_in_own_group([str(binary), spec], TEST_TIMEOUT_SECONDS)
    if code is None:
        return False, f"timed out after {TEST_TIMEOUT_SECONDS} s"
    lines = [line.strip() for line in output.splitlines()
             if "FAILED" in line or "with expansion" in line][:2]
    return code == 0, f"exit {code} {lines}"


def target_path(relative):
    path = (REPO / relative).resolve()
    if REPO not in path.parents or not path.is_file():
        raise ValueError(f"not a file inside the repository: {relative}")
    inside = path.relative_to(REPO)
    if inside.parts[0] not in ALLOWED_ROOTS or any(
            root == inside or root in inside.parents for root in FORBIDDEN_ROOTS):
        raise ValueError(f"outside src/, tools/ and tests/, or protected: {relative}")
    # Literal pathspecs: a '*' or '[' in a file name is not a glob.
    git_env = dict(os.environ, GIT_LITERAL_PATHSPECS="1")
    tracked = subprocess.run(["git", "ls-files", "--error-unmatch", "--", str(inside)],
                             cwd=REPO, capture_output=True, env=git_env)
    unchanged = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", str(inside)],
                               cwd=REPO, env=git_env)
    if tracked.returncode != 0 or unchanged.returncode != 0:
        raise ValueError(f"untracked or with uncommitted changes; commit it first: {relative}")
    return path


def write_atomically(path, data):
    temporary = None
    try:
        descriptor, temporary = tempfile.mkstemp(dir=path.parent, prefix=f".{path.name}.")
        with os.fdopen(descriptor, "wb") as file:
            file.write(data)
        os.chmod(temporary, path.stat().st_mode)
        os.replace(temporary, path)
    except BaseException:
        if temporary is not None:
            Path(temporary).unlink(missing_ok=True)
        raise


def restore(name, relative, path, original, mutated):
    # A second signal must not cut the restore short.
    previous = {number: signal.signal(number, signal.SIG_IGN)
                for number in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)}
    try:
        if path.read_bytes() == mutated:
            write_atomically(path, original)
            os.utime(path)
        else:
            print(f"{name}: WARNING, {relative} changed while mutated; left as it is, "
                  "check it with git diff", file=sys.stderr)
    except OSError as error:
        print(f"{name}: WARNING, could not restore {relative} ({error}); "
              f"run git checkout -- {relative}", file=sys.stderr)
    finally:
        for number, handler in previous.items():
            signal.signal(number, handler)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("mutations", help="JSON file with the mutations")
    parser.add_argument("spec", help="Catch2 test spec, such as '[unit]'")
    parser.add_argument("--preset", default="debug", help="CMake build preset (default: debug)")
    args = parser.parse_args()
    # One line per mutation as it happens, also when the output is a pipe.
    sys.stdout.reconfigure(line_buffering=True)
    if not re.fullmatch(r"[A-Za-z0-9_-]+", args.preset):
        parser.error("the preset name may hold only letters, digits, '_' and '-'")
    if args.spec.startswith("-"):
        parser.error("the test spec must not start with '-' (Catch2 would read an option)")

    binary = REPO / "build" / args.preset / "tests" / "CostalejanaTests"
    with open(args.mutations, encoding="utf-8") as file:
        mutations = json.load(file)

    ok, _ = build(args.preset)
    if not ok or not run_tests(binary, args.spec)[0]:
        print("mutate: the original does not build or does not pass these tests; "
              "mutation results would mean nothing", file=sys.stderr)
        return 1

    signal.signal(signal.SIGTERM, raise_interrupted)
    signal.signal(signal.SIGHUP, raise_interrupted)
    print("mutate: if this is killed outright, restore with `git checkout -- <file>`")

    all_killed = True
    for mutation in mutations:
        name = mutation["name"]
        try:
            path = target_path(mutation["file"])
        except ValueError as error:
            print(f"{name}: NOT APPLIED ({error})")
            all_killed = False
            continue
        original = path.read_bytes()
        old, new = mutation["old"].encode(), mutation["new"].encode()
        if original.count(old) != 1:
            print(f"{name}: NOT APPLIED (the text to replace is not there exactly once)")
            all_killed = False
            continue
        mutated = original.replace(old, new)
        try:
            write_atomically(path, mutated)
            ok, log = build(args.preset)
            if not ok:
                errors = [line for line in log.splitlines() if "error:" in line][:3]
                print(f"{name}: BUILD FAILED {errors}")
                continue
            passed, description = run_tests(binary, args.spec)
            if passed:
                print(f"{name}: SURVIVED")
                all_killed = False
            else:
                print(f"{name}: KILLED ({description})")
        finally:
            restore(name, mutation["file"], path, original, mutated)

    ok, _ = build(args.preset)
    print("original rebuilt:", "OK" if ok else "FAILED")
    return 0 if all_killed and ok else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (Interrupted, KeyboardInterrupt) as interruption:
        print(f"mutate: stopped ({interruption or 'Ctrl-C'}); the file under mutation was "
              "restored. Rebuild before trusting the binary, and check git status.",
              file=sys.stderr)
        sys.exit(1)
