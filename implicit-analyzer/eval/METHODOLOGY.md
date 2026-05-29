# Evaluation Methodology — Deliverables 4 & 5

This document explains how the analyzer is evaluated against the two
assignment deliverables that concern empirical validation:

- **Deliverable 4:** run on large OSS codebases, compare findings against
  known CVEs caused by implicit conversions.
- **Deliverable 5:** false-positive rate comparison against `-Wconversion`.

The whole pipeline is driven by `eval/run_evaluation.py`.

---

## What gets measured

For every source file in every target codebase, the harness records:

1. **Our findings** — the MEDIUM and HIGH findings the analyzer reports,
   with their full metadata (conversion kind, context, score).
2. **`-Wconversion` baseline** — the number of implicit-conversion warnings
   clang emits for the same file with `-Wconversion -Wsign-conversion`.
3. **CVE pattern matches** — whether any finding shares the conversion kind
   and context category of a known CVE.

---

## Deliverable 4 — CVE cross-referencing

### The honest framing

We do **not** claim to re-discover the exact vulnerable line in an old
version of each project — that would require checking out the specific
pre-patch commit for every CVE, which is out of scope. Instead we use the
standard academic approach: **pattern coverage**.

Each CVE in our database (`eval/run_evaluation.py`, `CVE_DATABASE`) is
annotated with the *signature* of its root cause:

- the conversion kind (`signed-unsigned`, `float-to-int`, `narrowing-int`)
- the set of contexts where that conversion is dangerous
  (`memory-allocation`, `array-index`, `comparison`, …)

A CVE's pattern is "detected" if the analyzer produces at least one finding
in the scanned codebase that matches that signature. This demonstrates that
**the analyzer flags the same class of hazard that caused the CVE**, which is
the property that matters for a preventative tool.

### The CVE database

| CVE | Project | Root-cause conversion | Dangerous context |
|-----|---------|----------------------|-------------------|
| CVE-2018-6789  | exim       | signed↔unsigned | allocation/arithmetic |
| CVE-2016-5118  | ImageMagick| signed↔unsigned | allocation |
| CVE-2017-7529  | nginx      | signed↔unsigned | arithmetic/comparison |
| CVE-2019-11043 | php-fpm    | narrowing int   | arithmetic/allocation |
| CVE-2015-8540  | libpng     | signed↔unsigned | array index |
| CVE-2014-8128  | libtiff    | float→int       | arithmetic/index |
| CVE-2016-9533  | libtiff    | narrowing int   | allocation |
| CVE-2017-9047  | libxml2    | signed↔unsigned | comparison |

You can extend this list by editing `CVE_DATABASE` in
`eval/run_evaluation.py`.

### Recommended target codebases

The three codebases used for the headline evaluation are chosen because they
are small enough to scan in minutes yet have documented conversion CVEs:

- **zlib** — compression, length-arithmetic bugs
- **libpng** — CVE-2015-8540 (negative array index)
- **libtiff** — CVE-2014-8128, CVE-2016-9533 (float→int, narrowing)

Fetch them with `./eval/fetch_oss.sh`.

---

## Deliverable 5 — False-positive rate vs `-Wconversion`

### The problem with `-Wconversion`

`-Wconversion` (and `-Wsign-conversion`) warn on **every** implicit
conversion that could change a value, regardless of context. On a real
codebase this produces hundreds or thousands of warnings, the overwhelming
majority of which are harmless — a conversion in a logging call, an
assignment to a wider type, a constant that obviously fits. This is why teams
turn the flag off: the signal-to-noise ratio is too low.

### Our metric: noise reduction

For each codebase we compute:

```
noise_reduction = 1 - (our_findings / wconversion_warnings)
```

Because the analyzer reports only MEDIUM/HIGH findings — conversions that are
*both* value-changing *and* in a dangerous context — our count is far smaller
than the raw `-Wconversion` count. The reduction percentage is a direct proxy
for false-positive suppression: it's the fraction of `-Wconversion`'s output
that our context model classifies as low-risk noise.

### Interpreting the number

A noise reduction of, say, **92%** means: for every 100 warnings
`-Wconversion` produced, the analyzer surfaced only 8 — the ones actually
worth a developer's attention. The remaining 92 were real conversions, but in
contexts (logging, widening, safe initialization) where they don't cause
bugs.

This is the core value proposition stated in the assignment background:
*"-Wconversion is too noisy"*. The evaluation quantifies exactly how much of
that noise the context model removes.

### A note on terminology

Strictly, a true false-positive rate requires ground-truth labels (which
conversions are *actually* bugs). Without hand-labelling thousands of sites,
no tool can report that precisely. The noise-reduction proxy is the
defensible, reproducible metric, and we are explicit that it is a proxy —
not a claim that every suppressed warning was provably safe.

---

## Running the evaluation

### Quick demo (no clones needed)

```bash
python3 eval/run_evaluation.py --demo --out eval/results
```

This runs against the bundled `examples/` folder so you can see the full
pipeline and output format in seconds.

### Full run against OSS

```bash
./eval/fetch_oss.sh          # clones zlib, libpng, libtiff
python3 eval/run_evaluation.py \
    --target zlib=eval/corpora/zlib \
    --target libpng=eval/corpora/libpng \
    --target libtiff=eval/corpora/libtiff \
    --file-limit 60 \
    --out eval/results
```

### Outputs

- `eval/results/aggregate.json` — full results, read by the frontend's
  Evaluation dashboard
- `eval/results/summary.md` — the human-readable report with both
  deliverables' tables
- `eval/results/cve_matches.json` — per-CVE detection status

Open the web frontend and click the **Evaluation** tab to see these rendered
interactively.
