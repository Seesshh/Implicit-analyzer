#!/usr/bin/env python3
"""
server.py - Local web frontend for the Implicit Conversion Hazard Analyzer.

Runs a small Flask app on http://127.0.0.1:5173 that lets you:

  * pick any .cpp/.c/.cc/.h file from the project tree (or upload one)
  * run the analyzer on it
  * see the findings list, ranked by risk
  * view the source with each hazardous line highlighted inline

No build step - the frontend is plain HTML/CSS/JS.

Run:
    cd frontend
    pip install flask        # one-time
    python3 server.py        # starts the server
    open http://127.0.0.1:5173
"""

from __future__ import annotations

import json
import os
import platform
import re
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

from flask import Flask, jsonify, request, send_from_directory


# ---------------------------------------------------------------------------
# Paths
# ---------------------------------------------------------------------------
HERE = Path(__file__).resolve().parent          # frontend/
PROJECT_ROOT = HERE.parent                       # implicit-analyzer/
STATIC_DIR = HERE / "static"
ANALYZER_BIN = PROJECT_ROOT / "build" / "implicit-analyzer"
WRAPPER = PROJECT_ROOT / "run-analyzer.sh"

# Directories we let the user browse for source files.  Anything outside
# these paths is rejected by the file API for safety.
ALLOWED_ROOTS = [
    PROJECT_ROOT / "examples",
    PROJECT_ROOT / "src",
    PROJECT_ROOT / "include",
]
SOURCE_EXTENSIONS = {".cpp", ".cc", ".cxx", ".c", ".h", ".hpp", ".hh"}

# Uploads land here in a temp directory, fresh per server run.
UPLOAD_DIR = Path(tempfile.mkdtemp(prefix="implicit-analyzer-uploads-"))


app = Flask(__name__, static_folder=str(STATIC_DIR), static_url_path="/static")


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
def _is_under(path: Path, roots: list[Path]) -> bool:
    """True if `path` is inside any of the allowed roots (after resolving)."""
    try:
        resolved = path.resolve()
    except OSError:
        return False
    for root in roots:
        try:
            resolved.relative_to(root.resolve())
            return True
        except ValueError:
            continue
    return False


def _safe_path(raw: str) -> Path | None:
    """Resolve a user-supplied path and ensure it's inside ALLOWED_ROOTS."""
    if not raw:
        return None
    p = (PROJECT_ROOT / raw).resolve() if not os.path.isabs(raw) else Path(raw).resolve()
    if not p.exists() or not p.is_file():
        return None
    if not _is_under(p, ALLOWED_ROOTS + [UPLOAD_DIR]):
        return None
    return p


def _build_compile_flags() -> list[str]:
    """Mirrors run-analyzer.sh: on macOS, inject -isysroot + -resource-dir."""
    flags = ["-std=c++17"]
    if platform.system() == "Darwin":
        try:
            sdk = subprocess.check_output(
                ["xcrun", "--show-sdk-path"], text=True
            ).strip()
            if sdk:
                flags += ["-isysroot", sdk]
        except (OSError, subprocess.CalledProcessError):
            pass
        # Try Homebrew clang first, then system clang.
        for clang in ("/opt/homebrew/opt/llvm/bin/clang",
                      "/usr/local/opt/llvm/bin/clang",
                      "clang"):
            try:
                rd = subprocess.check_output(
                    [clang, "-print-resource-dir"], text=True,
                    stderr=subprocess.DEVNULL
                ).strip()
                if rd:
                    flags += ["-resource-dir", rd]
                    break
            except (OSError, subprocess.CalledProcessError):
                continue
    return flags


def _run_analyzer(source: Path) -> dict[str, Any]:
    """
    Invoke the analyzer and return the parsed JSON report.

    We always write to a temp file (not the project's output/report.json)
    so concurrent requests don't clobber each other.
    """
    if not ANALYZER_BIN.exists():
        raise RuntimeError(
            f"analyzer binary not found at {ANALYZER_BIN}. "
            "Build it first with: cmake --build build -j"
        )

    json_out = Path(tempfile.mktemp(suffix=".json", prefix="report-"))
    cmd = [
        str(ANALYZER_BIN),
        str(source),
        f"--json-out={json_out}",
        "--no-color",
        "--quiet",
        "--",
        *_build_compile_flags(),
    ]

    proc = subprocess.run(
        cmd, capture_output=True, text=True, cwd=str(PROJECT_ROOT)
    )

    # The analyzer exits 10 when HIGH findings exist - that's success for us.
    if proc.returncode not in (0, 10):
        # Real failure: surface stderr so the UI can show it.
        return {
            "ok": False,
            "returncode": proc.returncode,
            "stderr": proc.stderr,
            "stdout": proc.stdout,
            "command": " ".join(shlex.quote(c) for c in cmd),
            "findings": [],
            "summary": {"high": 0, "medium": 0, "total": 0},
        }

    try:
        report = json.loads(json_out.read_text())
    except (OSError, json.JSONDecodeError) as exc:
        return {
            "ok": False,
            "returncode": proc.returncode,
            "stderr": f"failed to read JSON report: {exc}\n{proc.stderr}",
            "stdout": proc.stdout,
            "command": " ".join(shlex.quote(c) for c in cmd),
            "findings": [],
            "summary": {"high": 0, "medium": 0, "total": 0},
        }
    finally:
        try:
            json_out.unlink()
        except OSError:
            pass

    report["ok"] = True
    report["returncode"] = proc.returncode
    report["stderr"] = proc.stderr
    report["command"] = " ".join(shlex.quote(c) for c in cmd)
    return report


# ---------------------------------------------------------------------------
# Routes
# ---------------------------------------------------------------------------
@app.route("/")
def index() -> Any:
    return send_from_directory(str(STATIC_DIR), "index.html")


@app.route("/api/files")
def api_files() -> Any:
    """List source files under the allowed roots."""
    files: list[dict[str, str]] = []
    for root in ALLOWED_ROOTS:
        if not root.exists():
            continue
        for path in sorted(root.rglob("*")):
            if path.is_file() and path.suffix in SOURCE_EXTENSIONS:
                rel = path.relative_to(PROJECT_ROOT)
                files.append({
                    "path": str(rel),
                    "name": path.name,
                    "group": root.name,
                    "size": path.stat().st_size,
                })
    # Also include any uploaded files from this session.
    for path in sorted(UPLOAD_DIR.glob("*")):
        if path.is_file() and path.suffix in SOURCE_EXTENSIONS:
            files.append({
                "path": str(path),    # absolute - frontend sends back as-is
                "name": path.name,
                "group": "uploads",
                "size": path.stat().st_size,
            })
    return jsonify(files)


@app.route("/api/source")
def api_source() -> Any:
    """Return the raw text of a source file (for the right-hand viewer)."""
    raw = request.args.get("path", "")
    path = _safe_path(raw)
    if path is None:
        return jsonify({"error": f"file not found or not allowed: {raw}"}), 404
    try:
        return jsonify({
            "path": str(path.relative_to(PROJECT_ROOT))
                    if _is_under(path, ALLOWED_ROOTS) else str(path),
            "content": path.read_text(errors="replace"),
        })
    except OSError as exc:
        return jsonify({"error": str(exc)}), 500


@app.route("/api/analyze", methods=["POST"])
def api_analyze() -> Any:
    """Run the analyzer on a file the user picked."""
    data = request.get_json(silent=True) or {}
    raw = data.get("path", "")
    path = _safe_path(raw)
    if path is None:
        return jsonify({"error": f"file not found or not allowed: {raw}"}), 404

    try:
        report = _run_analyzer(path)
    except RuntimeError as exc:
        return jsonify({"error": str(exc)}), 500

    return jsonify(report)


@app.route("/api/upload", methods=["POST"])
def api_upload() -> Any:
    """Accept a single uploaded file, save it under UPLOAD_DIR."""
    if "file" not in request.files:
        return jsonify({"error": "no file in request"}), 400
    f = request.files["file"]
    name = os.path.basename(f.filename or "")
    if not name:
        return jsonify({"error": "empty filename"}), 400
    if Path(name).suffix not in SOURCE_EXTENSIONS:
        return jsonify({
            "error": f"unsupported file type. allowed: "
                     + ", ".join(sorted(SOURCE_EXTENSIONS))
        }), 400

    dest = UPLOAD_DIR / name
    f.save(str(dest))
    return jsonify({"ok": True, "path": str(dest), "name": name})


@app.route("/api/health")
def api_health() -> Any:
    return jsonify({
        "ok": True,
        "analyzer_built": ANALYZER_BIN.exists(),
        "analyzer_path": str(ANALYZER_BIN),
        "project_root": str(PROJECT_ROOT),
        "platform": platform.system(),
    })


@app.route("/api/eval")
def api_eval() -> Any:
    """Return the latest evaluation aggregate.json, if one exists."""
    candidates = [
        PROJECT_ROOT / "eval" / "results" / "aggregate.json",
    ]
    for path in candidates:
        if path.exists():
            try:
                return jsonify({
                    "ok": True,
                    "data": json.loads(path.read_text()),
                    "path": str(path),
                })
            except (OSError, json.JSONDecodeError) as exc:
                return jsonify({"ok": False, "error": str(exc)}), 500
    return jsonify({
        "ok": False,
        "error": "no evaluation results found. Run: "
                 "python3 eval/run_evaluation.py --demo --out eval/results",
    }), 404


# ---------------------------------------------------------------------------
# main
# ---------------------------------------------------------------------------
def main() -> None:
    port = int(os.environ.get("PORT", "5173"))
    host = os.environ.get("HOST", "127.0.0.1")

    print(f"Implicit Conversion Hazard Analyzer - web frontend")
    print(f"  project root: {PROJECT_ROOT}")
    print(f"  analyzer:     {ANALYZER_BIN} "
          f"({'OK' if ANALYZER_BIN.exists() else 'NOT BUILT YET'})")
    print(f"  uploads:      {UPLOAD_DIR}")
    print(f"  serving on:   http://{host}:{port}")
    print()
    if not ANALYZER_BIN.exists():
        print("WARNING: build the analyzer first:")
        print(f"  (cd {PROJECT_ROOT} && cmake --build build -j)")
        print()

    app.run(host=host, port=port, debug=False)


if __name__ == "__main__":
    main()
