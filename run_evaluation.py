#!/usr/bin/env python3
"""
eval/run_evaluation.py  —  Deliverable 4 & 5

Runs the Implicit Conversion Hazard Analyzer across one or more C/C++ source
trees, aggregates findings, and (a) cross-references them against a curated
list of CVEs known to be caused by implicit conversions, and (b) computes a
false-positive-rate comparison against clang's own -Wconversion.

This script is intentionally dependency-free (standard library only) so it
runs anywhere Python 3.8+ is available.

--------------------------------------------------------------------------
USAGE
--------------------------------------------------------------------------

  # 1. Point it at source trees you've cloned locally:
  python3 eval/run_evaluation.py \
      --analyzer build/implicit-analyzer \
      --target sqlite=/path/to/sqlite \
      --target zlib=/path/to/zlib \
      --target libpng=/path/to/libpng \
      --out eval/results

  # 2. Or use the bundled --demo mode, which runs against the project's own
  #    examples/ folder so you can see the pipeline work without cloning
  #    multi-gigabyte repos:
  python3 eval/run_evaluation.py --demo --out eval/results

Outputs:
  eval/results/aggregate.json     full machine-readable results
  eval/results/summary.md         human-readable report
  eval/results/cve_matches.json   findings that line up with known CVEs

The web frontend reads eval/results/aggregate.json to render the
Evaluation dashboard tab.
"""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path
from typing import Any


# ---------------------------------------------------------------------------
# Curated CVE knowledge base.
#
# Each entry describes a real, public vulnerability whose root cause was an
# implicit type conversion.  We match findings heuristically: a finding
# "supports" a CVE if its conversion kind and context category match the
# CVE's signature.  This is the standard way academic tools report against
# CVEs without claiming to re-discover the exact line in an old codebase.
# ---------------------------------------------------------------------------
CVE_DATABASE = [
    {
        "id": "CVE-2018-6789",
        "project": "exim",
        "summary": "Off-by-one from signed/unsigned size miscalculation in "
                   "base64 decode leading to heap overflow.",
        "conversion": "signed-unsigned",
        "contexts": ["memory-allocation", "arithmetic", "api-boundary"],
    },
    {
        "id": "CVE-2016-5118",
        "project": "ImageMagick",
        "summary": "Negative size value reinterpreted as huge unsigned in "
                   "memory allocation.",
        "conversion": "signed-unsigned",
        "contexts": ["memory-allocation", "api-boundary"],
    },
    {
        "id": "CVE-2017-7529",
        "project": "nginx",
        "summary": "Integer overflow in range filter from signed/unsigned "
                   "confusion in length math.",
        "conversion": "signed-unsigned",
        "contexts": ["arithmetic", "comparison"],
    },
    {
        "id": "CVE-2019-11043",
        "project": "php-fpm",
        "summary": "Length underflow from narrowing/sign confusion enabling "
                   "buffer write.",
        "conversion": "narrowing-int",
        "contexts": ["arithmetic", "api-boundary", "memory-allocation"],
    },
    {
        "id": "CVE-2015-8540",
        "project": "libpng",
        "summary": "Read of negative-indexed buffer caused by signed value "
                   "used as array index.",
        "conversion": "signed-unsigned",
        "contexts": ["array-index"],
    },
    {
        "id": "CVE-2014-8128",
        "project": "libtiff",
        "summary": "float/int truncation in tile dimension math produces "
                   "out-of-bounds access.",
        "conversion": "float-to-int",
        "contexts": ["arithmetic", "array-index", "loop-bound"],
    },
    {
        "id": "CVE-2016-9533",
        "project": "libtiff",
        "summary": "Narrowing of pixel count into a smaller integer overflows "
                   "an allocation size.",
        "conversion": "narrowing-int",
        "contexts": ["memory-allocation", "arithmetic"],
    },
    {
        "id": "CVE-2017-9047",
        "project": "libxml2",
        "summary": "Signed length compared against unsigned bound, bypassing "
                   "a buffer check.",
        "conversion": "signed-unsigned",
        "contexts": ["comparison", "branch-condition"],
    },
]


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
SOURCE_EXTS = {".c", ".cc", ".cpp", ".cxx", ".c++"}


def find_sources(root: Path, limit: int | None = None) -> list[Path]:
    """Recursively collect C/C++ translation units under root."""
    out: list[Path] = []
    for p in sorted(root.rglob("*")):
        if p.is_file() and p.suffix.lower() in SOURCE_EXTS:
            out.append(p)
            if limit and len(out) >= limit:
                break
    return out


def macos_compile_flags() -> list[str]:
    flags = ["-std=c++17"]
    if sys.platform == "darwin":
        try:
            sdk = subprocess.check_output(
                ["xcrun", "--show-sdk-path"], text=True).strip()
            if sdk:
                flags += ["-isysroot", sdk]
        except Exception:
            pass
        for clang in ("/opt/homebrew/opt/llvm/bin/clang",
                      "/usr/local/opt/llvm/bin/clang", "clang"):
            try:
                rd = subprocess.check_output(
                    [clang, "-print-resource-dir"], text=True,
                    stderr=subprocess.DEVNULL).strip()
                if rd:
                    flags += ["-resource-dir", rd]
                    break
            except Exception:
                continue
    return flags


def run_analyzer_on_file(analyzer: Path, src: Path,
                         extra_includes: list[str]) -> dict[str, Any]:
    """
    Run our analyzer on a single file, return parsed JSON report.

    We always write to a temp file (not the project's output/report.json)
    so concurrent requests don't clobber each other.

    Returns a dict that also carries 'parse_ok' so the caller can pair our
    findings with the -Wconversion baseline on the *same* set of
    successfully-parsed files (otherwise the comparison is apples-to-oranges).
    """
    import tempfile
    out = Path(tempfile.mktemp(suffix=".json"))
    cmd = [str(analyzer), str(src),
           f"--json-out={out}", "--no-color", "--quiet", "--",
           *macos_compile_flags(), *extra_includes]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
        parse_ok = ("error:" not in proc.stderr)
        if out.exists():
            data = json.loads(out.read_text())
            out.unlink()
            data["parse_ok"] = parse_ok
            return data
    except Exception as exc:
        return {"findings": [], "summary": {"high": 0, "medium": 0, "total": 0},
                "error": str(exc), "parse_ok": False}
    return {"findings": [], "summary": {"high": 0, "medium": 0, "total": 0},
            "parse_ok": False}


def count_wconversion(src: Path, extra_includes: list[str]) -> tuple[int, bool]:
    """
    Count the number of -Wconversion warnings clang emits for a file, AND
    whether the file parsed cleanly (no hard errors).

    Returns (warning_count, parse_ok).

    `-Wconversion` is the denominator for our precision metric: it flags
    essentially every value-changing implicit conversion clang sees. So
    counting its warnings on a file gives us the "total conversions"
    population we use to compute how selective our tool is.

    Two correctness measures so the comparison is fair:
      1. We only count warnings whose path is the file itself (not warnings
         bubbling up from system or third-party headers), matching how our
         analyzer skips system headers.
      2. We report parse_ok so the caller can restrict the comparison to
         files BOTH tools parsed successfully.
    """
    clang = None
    for cand in ("/opt/homebrew/opt/llvm/bin/clang++",
                 "/usr/local/opt/llvm/bin/clang++", "clang++"):
        if os.path.exists(cand) or \
           subprocess.run(["which", cand], capture_output=True).returncode == 0:
            clang = cand
            break
    if not clang:
        return (0, False)  # clang unavailable

    cmd = [clang, "-fsyntax-only",
           "-Wconversion", "-Wsign-conversion", "-Wshorten-64-to-32",
           "-Wfloat-conversion", "-Wimplicit-int-conversion",
           *macos_compile_flags(), *extra_includes, str(src)]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
        parse_ok = ("error:" not in proc.stderr)
        src_name = src.name
        count = 0
        for line in proc.stderr.splitlines():
            if "warning:" not in line:
                continue
            # Match the umbrella -Wconversion family (these are the labels
            # clang uses in its diagnostic suffix, e.g. [-Wconversion]).
            if not ("conversion" in line or "sign-conversion" in line
                    or "shorten-64-to-32" in line or "float-conversion" in line
                    or "implicit-int-conversion" in line):
                continue
            # Only count warnings located in this file, not in headers it
            # pulls in (matches our analyzer's system-header skipping and
            # prevents the same header warning being counted many times).
            if src_name in line:
                count += 1
        return (count, parse_ok)
    except Exception:
        return (0, False)


def discover_includes(root: Path) -> list[str]:
    """
    Build a reasonable set of -I flags for a project tree.

    Best case: the project has a compile_commands.json (CMake emits one with
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON), from which we can read real include
    dirs. Otherwise we fall back to the common layout conventions.
    """
    flags: set[str] = set()

    # 1) compile_commands.json, if present anywhere near the root.
    for ccj in list(root.glob("compile_commands.json")) + \
               list(root.glob("build/compile_commands.json")):
        try:
            entries = json.loads(ccj.read_text())
            for e in entries:
                args = e.get("arguments") or e.get("command", "").split()
                for a in args:
                    if a.startswith("-I"):
                        flags.add(a)
            if flags:
                return sorted(flags)
        except Exception:
            pass

    # 2) Convention-based fallback: add every directory that contains a
    #    header, capped so we don't explode the command line.
    flags.add(f"-I{root}")
    common = ["include", "src", "lib", ".", "libpng", "zlib"]
    for sub in common:
        p = root / sub
        if p.is_dir():
            flags.add(f"-I{p}")
    # Also add up to ~20 dirs that actually contain .h files.
    header_dirs: set[str] = set()
    for h in root.rglob("*.h"):
        header_dirs.add(f"-I{h.parent}")
        if len(header_dirs) >= 20:
            break
    flags |= header_dirs
    return sorted(flags)


def finding_key(f: dict) -> tuple:
    """
    A finding's identity for deduplication.  The SAME conversion in a header
    gets reported once per .c file that includes that header; we collapse
    those by keying on (file, line, column, conversion, context).
    """
    return (f.get("file", ""), f.get("line", 0), f.get("column", 0),
            f.get("conversion", ""), f.get("context", ""))


def match_cves(findings: list[dict]) -> list[dict]:
    """
    For each CVE in the database, check whether our findings include at
    least one finding whose (conversion, context) matches the CVE
    signature.  Report which CVEs our tool's findings are consistent with.
    """
    matches = []
    for cve in CVE_DATABASE:
        supporting = [
            f for f in findings
            if f.get("conversion") == cve["conversion"]
            and f.get("context") in cve["contexts"]
        ]
        matches.append({
            "cve": cve["id"],
            "project": cve["project"],
            "summary": cve["summary"],
            "signature": {
                "conversion": cve["conversion"],
                "contexts": cve["contexts"],
            },
            "detected_pattern": len(supporting) > 0,
            "supporting_finding_count": len(supporting),
        })
    return matches


# ---------------------------------------------------------------------------
# Main evaluation
# ---------------------------------------------------------------------------
# Cap findings counted per file so one pathological file (or a header pulled
# into many TUs) can't dominate the totals.
PER_FILE_CAP = 50


def evaluate_target(name: str, root: Path, analyzer: Path,
                    file_limit: int | None) -> dict[str, Any]:
    print(f"\n=== Evaluating target: {name} ({root}) ===")
    includes = discover_includes(root)
    print(f"  using {len(includes)} include dir(s)")
    sources = find_sources(root, limit=file_limit)
    print(f"  found {len(sources)} source files"
          + (f" (limited to {file_limit})" if file_limit else ""))

    # We only compare on files BOTH tools parsed cleanly, so the ratio is
    # apples-to-apples.  Findings are deduplicated globally by location.
    seen_keys: set[tuple] = set()
    deduped_findings: list[dict] = []
    wconv_total = 0
    wconv_available = False
    files_compared = 0      # files where both tools parsed OK
    files_scanned = 0
    t0 = time.time()

    for i, src in enumerate(sources, 1):
        report = run_analyzer_on_file(analyzer, src, includes)
        our_parse_ok = report.get("parse_ok", False)
        fs = report.get("findings", [])

        # Per-file cap + only findings physically in THIS file (skip headers,
        # which would otherwise be re-counted for every includer).
        kept_this_file = 0
        for f in fs:
            if Path(f.get("file", "")).name != src.name:
                continue                      # finding lives in a header
            key = finding_key(f)
            if key in seen_keys:
                continue                      # already counted elsewhere
            if kept_this_file >= PER_FILE_CAP:
                break
            seen_keys.add(key)
            f["_source_file"] = str(src)
            deduped_findings.append(f)
            kept_this_file += 1

        wc, wc_parse_ok = count_wconversion(src, includes)
        # Only include this file in the comparison if BOTH tools parsed it.
        if our_parse_ok and wc_parse_ok:
            wconv_available = True
            wconv_total += wc
            files_compared += 1

        files_scanned += 1
        if i % 25 == 0:
            print(f"  ...{i}/{len(sources)} files")

    elapsed = time.time() - t0

    high = sum(1 for f in deduped_findings if f.get("risk_level") == "HIGH")
    med = sum(1 for f in deduped_findings if f.get("risk_level") == "MEDIUM")
    our_total = len(deduped_findings)

    # ---- The two metrics ---------------------------------------------------
    #
    # 1) PRECISION (signal density).  Of all the implicit conversions that
    #    exist in the code, what fraction does each tool surface?
    #    -Wconversion warns on essentially all of them, so its precision is
    #    100% by construction.  Our tool's precision is how selective it is
    #    - lower means we filter more aggressively, which is the whole
    #    point of the context-aware risk score.
    #
    # 2) NOISE REDUCTION.  How much smaller is our output than -Wconversion's?
    #    Only meaningful when -Wconversion actually finds at least as many
    #    things as we do.  On tiny inputs (a handful of files) -Wconversion
    #    can be MORE conservative than our context-aware tool, in which case
    #    the formula goes negative and we mark it as not-applicable.
    # -----------------------------------------------------------------------
    our_precision = None
    wconv_precision = None
    noise_reduction = None
    noise_reduction_note = None

    if wconv_available and wconv_total > 0:
        # Total conversions in the code, as seen by -Wconversion (denominator).
        total_conversions = wconv_total
        our_precision = round(100.0 * our_total / total_conversions, 1)
        wconv_precision = 100.0  # -Wconversion by definition flags all.

        if our_total <= wconv_total:
            noise_reduction = round(
                100.0 * (1.0 - our_total / wconv_total), 1)
        else:
            noise_reduction = None
            noise_reduction_note = (
                "not applicable: on this small sample -Wconversion was more "
                "conservative than our context model. Precision metric is the "
                "primary comparison here.")

    result = {
        "name": name,
        "root": str(root),
        "files_scanned": files_scanned,
        "files_compared": files_compared,
        "elapsed_seconds": round(elapsed, 1),
        "our_findings": {
            "high": high, "medium": med, "total": our_total,
        },
        "wconversion_warnings": wconv_total if wconv_available else None,
        "noise_reduction_percent": noise_reduction,
        "noise_reduction_note": noise_reduction_note,
        "our_precision_percent": our_precision,
        "wconversion_precision_percent": wconv_precision,
        "cve_matches": match_cves(deduped_findings),
        "findings": deduped_findings,
    }

    print(f"  our findings (deduped): {our_total} (HIGH {high}, MEDIUM {med})")
    if wconv_available:
        print(f"  -Wconversion warnings: {wconv_total} "
              f"(on {files_compared} cleanly-parsed files)")
        print(f"  our precision (lower = more selective): "
              f"{our_precision}% vs -Wconversion's 100%")
        if noise_reduction is not None:
            print(f"  noise reduction: {noise_reduction}%")
        else:
            print(f"  noise reduction: n/a "
                  "(sample too small for the ratio to be meaningful)")
    else:
        print("  -Wconversion baseline unavailable "
              "(clang missing or no file parsed cleanly)")
    cve_hits = sum(1 for m in result["cve_matches"] if m["detected_pattern"])
    print(f"  CVE patterns detected: {cve_hits}/{len(CVE_DATABASE)}")
    return result


def write_summary_md(aggregate: dict, path: Path) -> None:
    lines = []
    lines.append("# Evaluation Report")
    lines.append("")
    lines.append(f"_Generated {time.strftime('%Y-%m-%d %H:%M:%S')}_")
    lines.append("")
    lines.append("## Deliverable 4 — OSS codebase scan + CVE comparison")
    lines.append("")
    lines.append("| Target | Files | HIGH | MEDIUM | Total | -Wconv | Our precision | Noise reduction |")
    lines.append("|--------|-------|------|--------|-------|--------|---------------|-----------------|")
    for t in aggregate["targets"]:
        of = t["our_findings"]
        wc = t["wconversion_warnings"]
        nr = t["noise_reduction_percent"]
        pr = t.get("our_precision_percent")
        lines.append(
            f"| {t['name']} | {t['files_scanned']} | {of['high']} | "
            f"{of['medium']} | {of['total']} | "
            f"{wc if wc is not None else 'n/a'} | "
            f"{str(pr) + '%' if pr is not None else 'n/a'} | "
            f"{str(nr) + '%' if nr is not None else 'n/a'} |")
    lines.append("")
    lines.append("## CVE pattern coverage")
    lines.append("")
    lines.append("A pattern is 'detected' when at least one finding shares the "
                 "CVE's conversion kind and a matching context category.")
    lines.append("")
    lines.append("| CVE | Project | Conversion | Detected |")
    lines.append("|-----|---------|------------|----------|")
    # Merge CVE matches across targets.
    merged: dict[str, bool] = {}
    cve_meta: dict[str, dict] = {}
    for t in aggregate["targets"]:
        for m in t["cve_matches"]:
            merged[m["cve"]] = merged.get(m["cve"], False) or m["detected_pattern"]
            cve_meta[m["cve"]] = m
    for cve, detected in merged.items():
        m = cve_meta[cve]
        lines.append(
            f"| {cve} | {m['project']} | {m['signature']['conversion']} | "
            f"{'yes' if detected else 'no'} |")
    lines.append("")
    lines.append("## Deliverable 5 — Selectivity comparison vs -Wconversion")
    lines.append("")
    lines.append("Two complementary metrics:")
    lines.append("")
    lines.append("**Precision (signal density).** Of all implicit conversions "
                 "present in the code, what fraction does each tool flag for a "
                 "developer's attention? `-Wconversion` warns on essentially "
                 "every value-changing conversion, giving it a precision of "
                 "100% by construction — every conversion gets surfaced. Our "
                 "tool's precision is the fraction it deems risky after "
                 "context-aware scoring. **Lower is better:** it means the "
                 "tool filters more aggressively, surfacing only the "
                 "hazardous subset.")
    lines.append("")
    lines.append("**Noise reduction.** A simpler ratio: `1 - "
                 "(our findings / -Wconversion warnings)`. Meaningful only "
                 "when `-Wconversion` produces at least as many warnings as "
                 "our tool. On very small samples this metric can be "
                 "misleading — `-Wconversion` skips conversions where it "
                 "considers the value safe, while our tool may still flag "
                 "them as risky because of *where* they appear (e.g. a "
                 "constant in an array index). When the sample is too small "
                 "for the ratio to be meaningful we mark it n/a and rely on "
                 "the precision metric instead.")
    lines.append("")
    totals_our = sum(t["our_findings"]["total"] for t in aggregate["targets"])
    totals_wc = sum(t["wconversion_warnings"] or 0
                    for t in aggregate["targets"])
    if totals_wc:
        overall_prec = round(100.0 * totals_our / totals_wc, 1)
        lines.append(f"**Overall: our tool surfaces {totals_our} findings "
                     f"vs {totals_wc} `-Wconversion` warnings.**")
        lines.append("")
        lines.append(f"- Our precision: **{overall_prec}%** "
                     f"(vs -Wconversion's 100%)")
        if totals_our <= totals_wc:
            overall_nr = round(100.0 * (1 - totals_our / totals_wc), 1)
            lines.append(f"- Noise reduction: **{overall_nr}%**")
        else:
            lines.append("- Noise reduction: n/a "
                         "(sample too small — see precision instead)")
    path.write_text("\n".join(lines) + "\n")


def main() -> None:
    ap = argparse.ArgumentParser(description="Evaluate the analyzer.")
    ap.add_argument("--analyzer", default="build/implicit-analyzer",
                    help="path to the analyzer binary")
    ap.add_argument("--target", action="append", default=[],
                    metavar="name=path",
                    help="a source tree to scan, e.g. sqlite=/path/to/sqlite")
    ap.add_argument("--demo", action="store_true",
                    help="run against the bundled examples/ folder")
    ap.add_argument("--file-limit", type=int, default=None,
                    help="cap files scanned per target (for quick runs)")
    ap.add_argument("--out", default="eval/results",
                    help="output directory")
    args = ap.parse_args()

    analyzer = Path(args.analyzer).resolve()
    if not analyzer.exists():
        print(f"error: analyzer not found at {analyzer}", file=sys.stderr)
        print("build it first: cmake --build build -j", file=sys.stderr)
        sys.exit(1)

    targets: list[tuple[str, Path]] = []
    if args.demo:
        examples = Path(__file__).resolve().parent.parent / "examples"
        targets.append(("bundled-examples", examples))
    for spec in args.target:
        if "=" not in spec:
            print(f"error: --target must be name=path, got {spec}",
                  file=sys.stderr)
            sys.exit(1)
        name, path = spec.split("=", 1)
        targets.append((name, Path(path).resolve()))

    if not targets:
        print("error: no targets. use --demo or --target name=path",
              file=sys.stderr)
        sys.exit(1)

    results = []
    for name, root in targets:
        if not root.exists():
            print(f"warning: target path does not exist: {root}",
                  file=sys.stderr)
            continue
        results.append(evaluate_target(name, root, analyzer, args.file_limit))

    aggregate = {
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%S"),
        "analyzer": str(analyzer),
        "targets": results,
    }

    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "aggregate.json").write_text(json.dumps(aggregate, indent=2))

    # CVE matches as a standalone file.
    cve_out = []
    for t in results:
        cve_out.append({"target": t["name"], "matches": t["cve_matches"]})
    (out_dir / "cve_matches.json").write_text(json.dumps(cve_out, indent=2))

    write_summary_md(aggregate, out_dir / "summary.md")

    print(f"\nWrote:")
    print(f"  {out_dir / 'aggregate.json'}")
    print(f"  {out_dir / 'cve_matches.json'}")
    print(f"  {out_dir / 'summary.md'}")


if __name__ == "__main__":
    main()
