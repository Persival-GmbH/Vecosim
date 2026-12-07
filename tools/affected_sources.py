#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Lists the C++ translation units in src/ and tests/ that a change since a git revision can affect, so a pull request
# only runs clang-tidy where needed. A translation unit is affected if it changed or includes a changed
# header, directly or through other project headers. Changes that can affect every file (build files, tool
# configuration, third-party libraries, shaders and other generated inputs) select all translation units. The
# CMakeLists.txt files in src/ and tests/ mostly list sources and are not treated that way; the full check after
# merging (on every push to main) covers the rest.
#
# Usage: tools/affected_sources.py <base_revision>     (prints one path per line, relative to the repository root)

import re
import subprocess
import sys
from collections import deque
from pathlib import PurePosixPath

SOURCE_ROOTS = ("src", "tests")
CODE_SUFFIXES = (".cpp", ".h")
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)

# Changed paths that can affect any translation unit.
GLOBAL_PREFIXES = ("CMakeLists.txt", "CMakePresets.json", "cmake/", "lib/", ".clang-tidy", "tools/check_style.sh", "tools/affected_sources.py",
                   ".github/workflows/")


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout.splitlines()


def project_files():
    return [path for path in git("ls-files", "--cached", "--others", "--exclude-standard", *SOURCE_ROOTS) if path.endswith(CODE_SUFFIXES)]


def resolve(include, including_file, known):
    """Maps an include to a project file: relative to src/, tests/ or the including file's folder."""
    candidates = [f"{root}/{include}" for root in SOURCE_ROOTS]
    candidates.append(str(PurePosixPath(including_file).parent / include))
    return next((candidate for candidate in candidates if candidate in known), None)


def dependents_graph(files):
    """Maps every project header to the project files that include it directly."""
    known = set(files)
    graph = {}
    for path in files:
        with open(path, encoding="utf-8", errors="replace") as file:
            for include in INCLUDE.findall(file.read()):
                header = resolve(include, path, known)
                if header is not None:
                    graph.setdefault(header, set()).add(path)
    return graph


def is_global(path):
    if any(path == prefix or path.startswith(prefix) for prefix in GLOBAL_PREFIXES):
        return True
    if PurePosixPath(path).name == "CMakeLists.txt":
        return False
    # Anything else under the source roots that is not C++ (shaders, schemas) feeds generated code.
    return path.startswith(tuple(f"{root}/" for root in SOURCE_ROOTS)) and not path.endswith(CODE_SUFFIXES)


def affected_sources(base):
    changed = git("diff", "--name-only", f"{base}...HEAD") + git("diff", "--name-only", "HEAD") + git("ls-files", "--others", "--exclude-standard")
    files = project_files()
    sources = sorted(path for path in files if path.endswith(".cpp"))
    existing = set(files)
    if any(is_global(path) for path in changed):
        return sources
    # A removed header can break any file that still includes it.
    if any(path.endswith(".h") and path.startswith(SOURCE_ROOTS) and path not in existing for path in changed):
        return sources

    graph = dependents_graph(files)
    affected = set()
    queue = deque(path for path in set(changed) if path in existing)
    while queue:
        path = queue.popleft()
        if path in affected:
            continue
        affected.add(path)
        queue.extend(graph.get(path, ()))
    return sorted(path for path in affected if path.endswith(".cpp"))


def main():
    if len(sys.argv) != 2:
        sys.exit("Usage: tools/affected_sources.py <base_revision>")
    for path in affected_sources(sys.argv[1]):
        print(path)


if __name__ == "__main__":
    main()
