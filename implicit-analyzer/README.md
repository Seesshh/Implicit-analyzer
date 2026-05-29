# Implicit Conversion Hazard Analyzer for C/C++

A production-quality Clang LibTooling static analyzer that detects dangerous
implicit type conversions in C and C++ code, ranks them by contextual risk,
and ships with **a local web frontend** for interactive exploration.

The analyzer is a command-line tool. The frontend is a small Flask app that
wraps it and renders findings in a three-pane editor-style layout — file
picker on the left, ranked findings in the middle, source code with inline
hazard highlights on the right.

---

## Table of contents

1. [What it detects](#what-it-detects)
2. [Quick start (one-shot)](#quick-start-one-shot)
3. [Installation - macOS (Homebrew LLVM)](#installation---macos-homebrew-llvm)
4. [Installation - Ubuntu / Debian](#installation---ubuntu--debian)
5. [Building the analyzer](#building-the-analyzer)
6. [Running the CLI](#running-the-cli)
7. [Running the web frontend](#running-the-web-frontend)
8. [What you should see (expected output)](#what-you-should-see-expected-output)
9. [How the risk model works](#how-the-risk-model-works)
10. [Architecture](#architecture)
11. [Project layout](#project-layout)
12. [Troubleshooting](#troubleshooting)
13. [Extending it](#extending-it)

---

## What it detects

Most real-world C/C++ memory-safety bugs are not buffer overruns — they're
silent integer conversions. The analyzer flags:

- `float -> int` truncations (especially in loop bounds and array indices)
- `signed <-> unsigned` reinterpretation (the `memcpy(dst, src, -1)` family)
- Narrowing integer conversions (`long -> int`, `int -> short`, etc.)
- `enum -> int` losses of type intent
- Implicit `int -> bool` collapses
- Floating-point precision loss (`double -> float`)

Each finding is scored along two axes — **what kind of conversion** and
**where it occurs** — producing a single risk number from `0` to `20`. Only
MEDIUM (`6+`) and HIGH (`13+`) findings are reported.

---

## Quick start (one-shot)

After installing LLVM (see below), the full pipeline is:

```bash
# 1. Build the analyzer (macOS - Homebrew LLVM)
LLVM_PREFIX="$(brew --prefix llvm)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_DIR="${LLVM_PREFIX}/lib/cmake/llvm" \
  -DClang_DIR="${LLVM_PREFIX}/lib/cmake/clang" \
  -DCMAKE_C_COMPILER="${LLVM_PREFIX}/bin/clang" \
  -DCMAKE_CXX_COMPILER="${LLVM_PREFIX}/bin/clang++"
cmake --build build -j

# 2. Run the CLI against an example
./run-analyzer.sh examples/dangerous.cpp

# 3. Or start the web UI
pip install -r frontend/requirements.txt
python3 frontend/server.py
# now open http://127.0.0.1:5173 in your browser
```

---

## Installation - macOS (Homebrew LLVM)

The system `/usr/bin/clang` (AppleClang) does **not** ship LibTooling, so a
Homebrew LLVM is required.

```bash
brew install llvm cmake python
```

This may take 5-15 minutes the first time. Once installed:

```bash
brew --prefix llvm
# /opt/homebrew/opt/llvm   (Apple Silicon)
# /usr/local/opt/llvm      (Intel Mac)
```

If you get `CMake Error: Could not find a package configuration file
provided by "LLVM"`, pass `LLVM_DIR` and `Clang_DIR` explicitly as shown in
the quick start.

If LLVM is found but CMake complains about *"check_c_source_compiles: C
needs to be enabled before use"*, the `CMakeLists.txt` in this project
already declares `project(implicit-analyzer C CXX)` to handle that —
make sure you're not looking at an older copy.

---

## Installation - Ubuntu / Debian

```bash
sudo apt update
sudo apt install \
    llvm-dev libclang-dev clang \
    cmake build-essential python3 python3-pip
```

The package manager places the CMake config files in standard locations,
so on Linux no `-DLLVM_DIR` hint is needed:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

---

## Building the analyzer

From the project root:

```bash
# Fresh build dir (always safe to nuke this)
rm -rf build

# macOS
LLVM_PREFIX="$(brew --prefix llvm)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_DIR="${LLVM_PREFIX}/lib/cmake/llvm" \
  -DClang_DIR="${LLVM_PREFIX}/lib/cmake/clang" \
  -DCMAKE_C_COMPILER="${LLVM_PREFIX}/bin/clang" \
  -DCMAKE_CXX_COMPILER="${LLVM_PREFIX}/bin/clang++"

# Linux
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release

# Then on both
cmake --build build -j
```

After a successful build the binary lives at `build/implicit-analyzer`.

---

## Running the CLI

The simplest invocation is the wrapper script, which handles macOS SDK
paths automatically:

```bash
./run-analyzer.sh examples/dangerous.cpp
```

Or call the binary directly, passing compile flags after `--`:

```bash
./build/implicit-analyzer examples/dangerous.cpp -- -std=c++17
```

If your project already has a `compile_commands.json` (CMake produces one
when invoked with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`), use `-p`:

```bash
./build/implicit-analyzer -p build/ src/foo.cpp src/bar.cpp
```

### CLI flags

| Flag | Effect |
|---|---|
| `--json-out=<path>` | Where to write the JSON report (default: `output/report.json`) |
| `--no-color` | Disable ANSI escapes (for piping or CI) |
| `--medium-threshold=N` | Override MEDIUM cutoff (default 6) |
| `--high-threshold=N` | Override HIGH cutoff (default 13) |
| `--quiet` | Suppress per-finding terminal output (JSON still written) |
| `-p <dir>` | Path to `compile_commands.json` |

The tool exits with status `10` if any HIGH finding is reported — handy for
CI failure gating.

---

## Running the web frontend

The frontend is a small Flask app. Install its one dependency, then run:

```bash
# One-time
pip install -r frontend/requirements.txt

# Start the server
python3 frontend/server.py
```

You should see:

```
Implicit Conversion Hazard Analyzer - web frontend
  project root: /Users/you/implicit-analyzer
  analyzer:     /Users/you/implicit-analyzer/build/implicit-analyzer (OK)
  uploads:      /tmp/implicit-analyzer-uploads-xxxxxxxx
  serving on:   http://127.0.0.1:5173

 * Running on http://127.0.0.1:5173
```

Then open **<http://127.0.0.1:5173>** in your browser.

### Using the UI

1. **Left pane (Sources)** lists every `.c`/`.cpp`/`.h` file under
   `examples/`, `src/`, and `include/`. Click any file to load it.
2. **+ upload** button accepts a single file from disk — useful for
   one-off checks of files outside the project tree.
3. **Middle pane (Findings)** is empty until you click **▶ run analysis**.
   After running it shows the HIGH and MEDIUM counts and a sorted list of
   findings. Click any finding to scroll the source viewer to that line;
   double-click to open a detail modal with the full message and fix-it.
4. **Right pane (Source)** renders the source with each flagged line
   highlighted in hazard colours (red for HIGH, amber for MEDIUM) and a
   one-line banner directly underneath showing the conversion and the
   suggested `static_cast<>` repair.

The UI talks to the analyzer through these endpoints — useful if you ever
want to script it:

| Method | Path | Purpose |
|---|---|---|
| `GET`  | `/api/health` | Server + analyzer status |
| `GET`  | `/api/files`  | List source files |
| `GET`  | `/api/source?path=<file>` | Fetch file contents |
| `POST` | `/api/analyze` (JSON body `{path: "..."}`) | Run analyzer, returns full JSON report |
| `POST` | `/api/upload` (multipart `file`) | Save an uploaded file |

To change the port: `PORT=8080 python3 frontend/server.py`.

---

## What you should see (expected output)

### CLI on `examples/dangerous.cpp`

```
[HIGH RISK] examples/dangerous.cpp:45:9
  conversion: signed-unsigned  (int -> unsigned int)
  context:    branch-condition
  score:      14  (conversion=7, context=7)
  message:    Implicit signedness change between int and unsigned int may
              reinterpret negative values in branch-condition context.
  snippet:    n
  fix:        static_cast<unsigned int>(n)

[HIGH RISK] examples/dangerous.cpp:35:13
  conversion: float-to-int  (double -> int)
  context:    initialization
  score:      13  (conversion=8, context=5)
  ...

[MEDIUM RISK] examples/dangerous.cpp:56:17
  conversion: narrowing-int  (long -> int)
  context:    api-boundary
  score:      12  (conversion=6, context=6)
  ...

==================== Analysis Summary ====================
  HIGH:   2
  MEDIUM: 4
  Total reported: 6
==========================================================
JSON report written to: output/report.json
```

(Numbers and exact set of findings will vary slightly with your Clang
version. What matters is that the dangerous file produces several
MEDIUM/HIGH findings and `examples/safe.cpp` produces none.)

### Web UI

When you load `http://127.0.0.1:5173`:

- The top right shows a green **`ready · Darwin`** (or Linux) badge once
  the analyzer is built.
- The left pane lists three example files plus the analyzer's own sources.
- Click `dangerous.cpp`, hit **run analysis**, and within a second you'll
  see six finding cards, summary numbers (HIGH/MEDIUM/total) at the top of
  the middle pane, and the source on the right with red and amber stripes
  on the offending lines, each followed by a small banner showing the
  suggested fix.

A green `ready` badge plus a successful analysis on `examples/dangerous.cpp`
means everything is correctly wired.

---

## How the risk model works

Every finding's score is the sum of two axes.

**Conversion severity** — what kind of cast is it?

| Conversion           | Weight |
|----------------------|--------|
| float -> int         |   8    |
| signed <-> unsigned  |   7    |
| narrowing int        |   6    |
| enum -> int          |   5    |
| precision loss       |   4    |
| int -> bool          |   3    |
| widening             |   1    |

**Context severity** — where in the program does it occur?

| Context              | Weight |
|----------------------|--------|
| array index          |  10    |
| loop bound           |   9    |
| memory allocation    |   9    |
| comparison           |   8    |
| branch condition     |   7    |
| switch condition     |   7    |
| API boundary         |   6    |
| initialization       |   5    |
| arithmetic           |   4    |
| unknown              |   2    |
| logging              |   1    |

**Severity buckets**

| Total score | Level   | Reported? |
|-------------|---------|-----------|
| 0 - 5       | LOW     | no        |
| 6 - 12      | MEDIUM  | yes       |
| 13+         | HIGH    | yes       |

So `float -> int` (8) inside a `loop bound` (9) totals 17 — HIGH. A
`widening` (1) cast in `logging` (1) totals 2 — suppressed.

---

## Evaluation (Deliverables 4 & 5)

The `eval/` folder contains a dependency-free evaluation harness that runs
the analyzer across OSS codebases, cross-references findings against known
CVEs, and compares the false-positive rate against `-Wconversion`.

### Quick demo (no clones needed)

```bash
python3 eval/run_evaluation.py --demo --out eval/results
```

This scans the bundled `examples/` folder and writes three files:
`eval/results/aggregate.json`, `summary.md`, and `cve_matches.json`. The
web frontend's **Evaluation** tab reads `aggregate.json` and renders it.

### Full run against three OSS codebases

```bash
./eval/fetch_oss.sh          # clones zlib, libpng, libtiff into eval/corpora/
python3 eval/run_evaluation.py \
    --target zlib=eval/corpora/zlib \
    --target libpng=eval/corpora/libpng \
    --target libtiff=eval/corpora/libtiff \
    --file-limit 60 \
    --out eval/results
```

### What the two deliverables measure

**Deliverable 4 — CVE cross-referencing.** Each CVE in the harness's
database is annotated with its root-cause signature (conversion kind +
dangerous contexts). A CVE's pattern is "detected" when the analyzer
produces at least one finding matching that signature in the scanned code.
This shows the tool flags the same *class* of hazard that caused the CVE.

**Deliverable 5 — false-positive comparison.** For each file the harness
also counts how many warnings `-Wconversion -Wsign-conversion` emits, then
computes `noise_reduction = 1 - (our_findings / wconversion_warnings)`. Since
the analyzer reports only context-relevant MEDIUM/HIGH findings, this number
quantifies how much of `-Wconversion`'s notorious noise the context model
suppresses.

Full methodology, including the CVE database and the honest framing of what
"detection" and "false-positive proxy" mean, is in
[`eval/METHODOLOGY.md`](eval/METHODOLOGY.md).

---

## Frontend metadata & views

The web UI has two tabs:

**Analyzer** — the three-pane view (files / findings / source). Clicking a
finding now also populates an **AST metadata** inspector at the bottom of the
source pane, showing the Clang `CastKind`, the enclosing function, the full
parent-node chain (e.g. `IfStmt > BinaryOperator > ImplicitCastExpr`), the
source range, the bit widths and signedness of both types, and whether the
cast came from a macro expansion. The same metadata appears in the
double-click detail modal and in the JSON report under a `metadata` key.

**Evaluation** — renders the latest `eval/results/aggregate.json` as a
dashboard: headline stat cards, the Deliverable 4 per-target table with
noise-reduction bars, the CVE coverage table, and the Deliverable 5
comparison.


```
                       +------------------------------+
                       |   Web frontend (browser)     |
                       |   index.html + app.js        |
                       +-------+-----------------+----+
                              /api/files,     /api/analyze
                              /api/source     (POST {path})
                                 |              |
                                 v              v
                       +------------------------------+
                       |   frontend/server.py         |
                       |   - shells out to binary     |
                       |   - parses JSON output       |
                       +--------------+---------------+
                                      | subprocess
                                      v
   +---------------------+   +------------------------------+
   | source.cpp / .c ----+-->|  implicit-analyzer           |
   +---------------------+   |  (LibTooling, C++17)         |
                             +------------------------------+
                             | Clang frontend -> AST        |
                             |          |                   |
                             |          v                   |
                             | ConversionVisitor            |
                             |   (RecursiveASTVisitor)      |
                             |          |                   |
                             |   +------+-------+           |
                             |   v              v           |
                             | RiskModel  ContextAnalyzer   |
                             |                  |           |
                             |                  v           |
                             |       parent AST walk        |
                             |                              |
                             |   -> JSON report             |
                             |   -> terminal diagnostics    |
                             +------------------------------+
```

---

## Project layout

```
implicit-analyzer/
|
|-- CMakeLists.txt           # build configuration
|-- README.md                # this file
|-- run-analyzer.sh          # macOS-friendly CLI wrapper
|
|-- include/                 # analyzer headers
|   |-- ConversionVisitor.h
|   |-- RiskModel.h
|   |-- ContextAnalyzer.h
|   |-- Diagnostics.h
|   |-- JsonReporter.h
|   `-- FixSuggestions.h
|
|-- src/                     # analyzer sources
|   |-- main.cpp
|   |-- ConversionVisitor.cpp
|   |-- RiskModel.cpp
|   |-- ContextAnalyzer.cpp
|   |-- Diagnostics.cpp
|   |-- JsonReporter.cpp
|   `-- FixSuggestions.cpp
|
|-- examples/
|   |-- dangerous.cpp        # produces HIGH/MEDIUM findings
|   |-- safe.cpp             # produces none
|   `-- signed_bug.cpp       # focused signed/unsigned cases
|
|-- frontend/                # web UI
|   |-- server.py            # Flask app
|   |-- requirements.txt
|   `-- static/
|       |-- index.html
|       |-- style.css
|       `-- app.js
|
`-- output/
    `-- report.json          # default JSON report path
```

---

## Troubleshooting

**`Could not find a package configuration file provided by "LLVM"`**
Pass `-DLLVM_DIR=$(brew --prefix llvm)/lib/cmake/llvm` and the matching
`-DClang_DIR=$(brew --prefix llvm)/lib/cmake/clang` to `cmake`.

**`check_c_source_compiles: C: needs to be enabled before use`**
Already fixed in this project's `CMakeLists.txt` via
`project(implicit-analyzer C CXX)`. If you still see it, you have a stale
`build/` from a prior version — `rm -rf build` and reconfigure.

**`'stdio.h' file not found` / `error: no such file or directory`** when
running the analyzer on macOS
Use `./run-analyzer.sh` instead of calling the binary directly — it adds
`-isysroot $(xcrun --show-sdk-path)` and the Homebrew clang resource dir
that system headers need. Or pass them by hand:

```bash
./build/implicit-analyzer examples/dangerous.cpp -- \
  -std=c++17 \
  -isysroot "$(xcrun --show-sdk-path)" \
  -resource-dir "$(clang -print-resource-dir)"
```

**Server says `analyzer not built`**
Build first (`cmake --build build -j`), then restart `server.py`.

**Port 5173 already in use**
`PORT=8080 python3 frontend/server.py`

**`pip install flask` fails with "externally-managed-environment"**
Use a virtualenv: `python3 -m venv .venv && source .venv/bin/activate &&
pip install -r frontend/requirements.txt`. Then run the server with that
same virtualenv active.

---

## Extending it

Some natural directions, in roughly increasing order of effort:

- **More conversion kinds** — pointer-to-int, function-pointer conversions.
  Add a `ConversionKind` value, a weight in `RiskModel`, and a branch in
  `ConversionVisitor::classifyCast`.
- **More contexts** — thread APIs, file-descriptor APIs, etc. Add a
  detector in `ContextAnalyzer::classify`.
- **SARIF output** for GitHub code-scanning. Replace `JsonReporter` with
  a SARIF emitter.
- **Path-sensitive analysis** — integrate with `clang::ento::CheckerManager`
  to know whether the converted value is *actually* negative on any
  feasible path.
- **Per-project allow-lists** — read a YAML file that suppresses findings
  by glob + conversion kind.
- **Frontend: diff view** — show changes between two analyzer runs to make
  PR review easier.

PRs welcome.
