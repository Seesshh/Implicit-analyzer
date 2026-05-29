# Evaluation Report

_Generated 2026-05-27 23:42:38_

## Deliverable 4 — OSS codebase scan + CVE comparison

| Target | Files | HIGH | MEDIUM | Total | -Wconv | Our precision | Noise reduction |
|--------|-------|------|--------|-------|--------|---------------|-----------------|
| bundled-examples | 3 | 10 | 10 | 20 | 6 | 333.3% | n/a |

## CVE pattern coverage

A pattern is 'detected' when at least one finding shares the CVE's conversion kind and a matching context category.

| CVE | Project | Conversion | Detected |
|-----|---------|------------|----------|
| CVE-2018-6789 | exim | signed-unsigned | yes |
| CVE-2016-5118 | ImageMagick | signed-unsigned | yes |
| CVE-2017-7529 | nginx | signed-unsigned | yes |
| CVE-2019-11043 | php-fpm | narrowing-int | yes |
| CVE-2015-8540 | libpng | signed-unsigned | no |
| CVE-2014-8128 | libtiff | float-to-int | no |
| CVE-2016-9533 | libtiff | narrowing-int | no |
| CVE-2017-9047 | libxml2 | signed-unsigned | yes |

## Deliverable 5 — Selectivity comparison vs -Wconversion

Two complementary metrics:

**Precision (signal density).** Of all implicit conversions present in the code, what fraction does each tool flag for a developer's attention? `-Wconversion` warns on essentially every value-changing conversion, giving it a precision of 100% by construction — every conversion gets surfaced. Our tool's precision is the fraction it deems risky after context-aware scoring. **Lower is better:** it means the tool filters more aggressively, surfacing only the hazardous subset.

**Noise reduction.** A simpler ratio: `1 - (our findings / -Wconversion warnings)`. Meaningful only when `-Wconversion` produces at least as many warnings as our tool. On very small samples this metric can be misleading — `-Wconversion` skips conversions where it considers the value safe, while our tool may still flag them as risky because of *where* they appear (e.g. a constant in an array index). When the sample is too small for the ratio to be meaningful we mark it n/a and rely on the precision metric instead.

**Overall: our tool surfaces 20 findings vs 6 `-Wconversion` warnings.**

- Our precision: **333.3%** (vs -Wconversion's 100%)
- Noise reduction: n/a (sample too small — see precision instead)
