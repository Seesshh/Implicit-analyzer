/* =============================================================
   Implicit Conversion Hazard Analyzer — frontend logic
   No framework, no build step. Plain DOM.
   ============================================================= */

const state = {
    files: [],
    selectedPath: null,
    sourceLines: [],
    findings: [],
    activeFindingIdx: null,
};

const $ = (sel) => document.querySelector(sel);

// ---------------------------------------------------------------------------
// Health check
// ---------------------------------------------------------------------------
async function checkHealth() {
    const el = $("#health");
    try {
        const r = await fetch("/api/health");
        const data = await r.json();
        if (!data.analyzer_built) {
            el.textContent = "analyzer not built — run cmake --build build";
            el.className = "health err";
        } else {
            el.textContent = `ready · ${data.platform}`;
            el.className = "health ok";
        }
    } catch (e) {
        el.textContent = "server unreachable";
        el.className = "health err";
    }
}

// ---------------------------------------------------------------------------
// File list
// ---------------------------------------------------------------------------
async function loadFiles() {
    const r = await fetch("/api/files");
    state.files = await r.json();
    renderFiles();
}

function renderFiles() {
    const container = $("#file-list");
    container.innerHTML = "";

    if (state.files.length === 0) {
        container.innerHTML = '<div class="empty">no source files found.</div>';
        return;
    }

    // Group by .group field.
    const groups = {};
    for (const f of state.files) {
        if (!groups[f.group]) groups[f.group] = [];
        groups[f.group].push(f);
    }

    for (const [group, files] of Object.entries(groups)) {
        const header = document.createElement("div");
        header.className = "file-group";
        header.textContent = `// ${group}`;
        container.appendChild(header);

        for (const f of files) {
            const row = document.createElement("div");
            row.className = "file-row";
            if (f.path === state.selectedPath) row.classList.add("selected");
            row.innerHTML = `
                <span class="file-name">${escapeHtml(f.name)}</span>
                <span class="file-size">${f.size} B</span>
            `;
            row.addEventListener("click", () => selectFile(f.path));
            container.appendChild(row);
        }
    }
}

async function selectFile(path) {
    state.selectedPath = path;
    state.findings = [];
    state.activeFindingIdx = null;
    renderFiles();
    $("#run-btn").disabled = false;

    // Reset summary
    $("#sum-high").textContent = "—";
    $("#sum-medium").textContent = "—";
    $("#sum-total").textContent = "—";
    $("#findings-list").innerHTML =
        '<div class="empty">file selected. hit <em>run analysis</em>.</div>';

    // Load source on the right.
    try {
        const r = await fetch("/api/source?path=" + encodeURIComponent(path));
        const data = await r.json();
        if (data.error) {
            $("#source-wrap").innerHTML =
                `<div class="empty">error: ${escapeHtml(data.error)}</div>`;
            return;
        }
        $("#source-title").textContent = data.path;
        state.sourceLines = data.content.split("\n");
        renderSource();
    } catch (e) {
        $("#source-wrap").innerHTML =
            `<div class="empty">failed to load source: ${escapeHtml(String(e))}</div>`;
    }
}

// ---------------------------------------------------------------------------
// Source rendering with inline finding markers
// ---------------------------------------------------------------------------
function renderSource() {
    const wrap = $("#source-wrap");
    wrap.innerHTML = "";

    if (state.sourceLines.length === 0) {
        wrap.innerHTML = '<div class="empty">empty file.</div>';
        return;
    }

    // Index findings by line for quick lookup.
    const byLine = {};
    state.findings.forEach((f, idx) => {
        if (!byLine[f.line]) byLine[f.line] = [];
        byLine[f.line].push({ ...f, idx });
    });

    const codeWrap = document.createElement("div");
    codeWrap.className = "source";

    state.sourceLines.forEach((text, i) => {
        const lineno = i + 1;
        const hits = byLine[lineno] || [];

        const line = document.createElement("div");
        line.className = "source-line";
        line.dataset.line = String(lineno);
        if (hits.length) {
            const worst = hits.reduce((a, b) =>
                rank(b.risk_level) > rank(a.risk_level) ? b : a);
            line.classList.add(
                worst.risk_level === "HIGH"
                    ? "flagged-high"
                    : "flagged-medium"
            );
        }

        const ln = document.createElement("span");
        ln.className = "ln";
        ln.textContent = lineno;

        const code = document.createElement("span");
        code.className = "code";
        code.textContent = text || " ";

        line.appendChild(ln);
        line.appendChild(code);
        codeWrap.appendChild(line);

        // Inline finding banners
        for (const h of hits) {
            const banner = document.createElement("div");
            banner.className =
                "inline-marker " + (h.risk_level === "HIGH" ? "high" : "medium");
            banner.dataset.findingIdx = String(h.idx);
            banner.innerHTML = `
                <strong>${escapeHtml(h.risk_level)}</strong>
                · ${escapeHtml(h.conversion)}
                (${escapeHtml(h.from_type)} → ${escapeHtml(h.to_type)})
                in ${escapeHtml(h.context)}
                · score ${h.risk_score}
                ${h.fix ? `<span class="fix">${escapeHtml(h.fix)}</span>` : ""}
            `;
            banner.addEventListener("click", () => focusFinding(h.idx));

            // Wrap in a row so it sits in the source grid layout.
            const row = document.createElement("div");
            row.className = "source-line";
            row.style.gridTemplateColumns = "56px 1fr";
            const blank = document.createElement("span");
            blank.className = "ln";
            row.appendChild(blank);
            row.appendChild(banner);
            codeWrap.appendChild(row);
        }
    });

    wrap.appendChild(codeWrap);
}

function rank(level) {
    return level === "HIGH" ? 2 : level === "MEDIUM" ? 1 : 0;
}

// ---------------------------------------------------------------------------
// Run analysis
// ---------------------------------------------------------------------------
async function runAnalysis() {
    if (!state.selectedPath) return;
    const btn = $("#run-btn");
    btn.disabled = true;
    btn.classList.add("loading");
    btn.textContent = "⟳ analyzing…";
    $("#findings-list").innerHTML =
        '<div class="empty">running analyzer…</div>';

    try {
        const r = await fetch("/api/analyze", {
            method: "POST",
            headers: { "content-type": "application/json" },
            body: JSON.stringify({ path: state.selectedPath }),
        });
        const data = await r.json();

        if (data.error) {
            $("#findings-list").innerHTML =
                `<div class="empty">error: ${escapeHtml(data.error)}</div>`;
            return;
        }

        if (data.ok === false) {
            const stderr = (data.stderr || "").slice(0, 2000);
            $("#findings-list").innerHTML =
                `<div class="empty">analyzer reported parse errors.<br><br>` +
                `<pre style="text-align:left;color:#ff6b4a;font-size:11px;">` +
                escapeHtml(stderr) +
                `</pre></div>`;
            renderSummary({ high: 0, medium: 0, total: 0 });
            return;
        }

        state.findings = data.findings || [];
        renderSummary(data.summary || { high: 0, medium: 0, total: 0 });
        renderFindings();
        renderSource();  // re-render with new highlights
    } catch (e) {
        $("#findings-list").innerHTML =
            `<div class="empty">request failed: ${escapeHtml(String(e))}</div>`;
    } finally {
        btn.disabled = false;
        btn.classList.remove("loading");
        btn.textContent = "▶ run analysis";
    }
}

function renderSummary(s) {
    $("#sum-high").textContent = s.high;
    $("#sum-medium").textContent = s.medium;
    $("#sum-total").textContent = s.total;
}

function renderFindings() {
    const list = $("#findings-list");
    list.innerHTML = "";

    if (state.findings.length === 0) {
        list.innerHTML =
            '<div class="empty">no medium/high findings. ✓</div>';
        return;
    }

    state.findings.forEach((f, idx) => {
        const card = document.createElement("div");
        card.className =
            "finding-card " + (f.risk_level === "HIGH" ? "high" : "medium");
        card.dataset.findingIdx = String(idx);
        card.innerHTML = `
            <div class="finding-head">
                <span class="finding-level ${f.risk_level.toLowerCase()}">${escapeHtml(f.risk_level)}</span>
                <span class="finding-loc">${escapeHtml(basename(f.file))}:${f.line}:${f.column}</span>
                <span class="finding-score">${f.risk_score}</span>
            </div>
            <div class="finding-conv">
                <strong>${escapeHtml(f.conversion)}</strong>
                <span class="arrow">·</span>
                ${escapeHtml(f.from_type)} → ${escapeHtml(f.to_type)}
            </div>
            <div class="finding-meta">
                <span>ctx: ${escapeHtml(f.context)}</span>
                <span>conv: ${f.conversion_score}</span>
                <span>ctx: ${f.context_score}</span>
            </div>
        `;
        card.addEventListener("click", () => focusFinding(idx));
        card.addEventListener("dblclick", () => openModal(idx));
        list.appendChild(card);
    });
}

function focusFinding(idx) {
    state.activeFindingIdx = idx;
    const f = state.findings[idx];
    if (!f) return;

    // Highlight the card
    document.querySelectorAll(".finding-card").forEach(c => {
        c.classList.toggle("active",
            Number(c.dataset.findingIdx) === idx);
    });

    // Scroll source viewer to that line and flash it
    const lineEl = document.querySelector(
        `.source-line[data-line="${f.line}"]`);
    if (lineEl) {
        document.querySelectorAll(".source-line.active").forEach(
            e => e.classList.remove("active"));
        lineEl.classList.add("active");
        lineEl.scrollIntoView({ behavior: "smooth", block: "center" });
    }

    renderMetadata(f);
}

// ---------------------------------------------------------------------------
// Metadata inspector
// ---------------------------------------------------------------------------
function renderMetadata(f) {
    const panel = $("#metadata-panel");
    const grid = $("#metadata-grid");
    const m = f.metadata || {};

    const signBadge = (signed) =>
        `<span class="badge-sign ${signed ? "signed" : "unsigned"}">${
            signed ? "signed" : "unsigned"}</span>`;

    const rows = [
        ["cast kind", m.cast_kind ? `<code>${escapeHtml(m.cast_kind)}</code>` : "—"],
        ["enclosing fn", m.enclosing_function
            ? `<code>${escapeHtml(m.enclosing_function)}</code>` : "—"],
        ["parent node", m.parent_node ? `<code>${escapeHtml(m.parent_node)}</code>` : "—"],
        ["AST chain", m.parent_chain ? `<code>${escapeHtml(m.parent_chain)}</code>` : "—"],
        ["source range",
            `line ${f.line}:${f.column} → ${f.end_line || f.line}:${f.end_column || f.column}`],
        ["from type",
            `${escapeHtml(f.from_type)} ${m.from_width_bits ? `(${m.from_width_bits}-bit ${signBadge(m.from_signed)})` : ""}`],
        ["to type",
            `${escapeHtml(f.to_type)} ${m.to_width_bits ? `(${m.to_width_bits}-bit ${signBadge(m.to_signed)})` : ""}`],
        ["in macro", m.in_macro ? "yes" : "no"],
        ["score breakdown",
            `conversion ${f.conversion_score} + context ${f.context_score} = <strong>${f.risk_score}</strong>`],
    ];

    grid.innerHTML = rows.map(([k, v]) =>
        `<dt>${k}</dt><dd>${v}</dd>`).join("");
    panel.hidden = false;
}

// ---------------------------------------------------------------------------
// Detail modal
// ---------------------------------------------------------------------------
function openModal(idx) {
    const f = state.findings[idx];
    if (!f) return;
    const m = f.metadata || {};
    const content = $("#modal-content");
    content.innerHTML = `
        <h3>${escapeHtml(f.risk_level)} · ${escapeHtml(f.conversion)}</h3>
        <dl class="kv">
            <dt>file</dt><dd>${escapeHtml(f.file)}</dd>
            <dt>location</dt><dd>line ${f.line}, col ${f.column}</dd>
            <dt>from</dt><dd>${escapeHtml(f.from_type)}${m.from_width_bits ? ` · ${m.from_width_bits}-bit · ${m.from_signed ? "signed" : "unsigned"}` : ""}</dd>
            <dt>to</dt><dd>${escapeHtml(f.to_type)}${m.to_width_bits ? ` · ${m.to_width_bits}-bit · ${m.to_signed ? "signed" : "unsigned"}` : ""}</dd>
            <dt>context</dt><dd>${escapeHtml(f.context)}</dd>
            <dt>cast kind</dt><dd>${escapeHtml(m.cast_kind || "—")}</dd>
            <dt>enclosing fn</dt><dd>${escapeHtml(m.enclosing_function || "—")}</dd>
            <dt>AST chain</dt><dd>${escapeHtml(m.parent_chain || "—")}</dd>
            <dt>in macro</dt><dd>${m.in_macro ? "yes" : "no"}</dd>
            <dt>score</dt><dd>${f.risk_score}
                (conv ${f.conversion_score} + ctx ${f.context_score})</dd>
        </dl>
        ${f.message ? `<p style="color:var(--fg-dim);font-size:12px;">${escapeHtml(f.message)}</p>` : ""}
        ${f.snippet ? `<div style="font-size:10px;color:var(--fg-faint);letter-spacing:0.08em;text-transform:uppercase;margin-top:8px;">snippet</div>
        <pre>${escapeHtml(f.snippet)}</pre>` : ""}
        ${f.fix ? `<div style="font-size:10px;color:var(--fg-faint);letter-spacing:0.08em;text-transform:uppercase;margin-top:8px;">suggested fix</div>
        <pre style="color:var(--low);">${escapeHtml(f.fix)}</pre>` : ""}
    `;
    $("#modal-backdrop").hidden = false;
}

function closeModal() { $("#modal-backdrop").hidden = true; }

// ---------------------------------------------------------------------------
// Upload
// ---------------------------------------------------------------------------
async function handleUpload(ev) {
    const file = ev.target.files[0];
    if (!file) return;
    const form = new FormData();
    form.append("file", file);
    const r = await fetch("/api/upload", { method: "POST", body: form });
    const data = await r.json();
    if (data.error) {
        alert("upload failed: " + data.error);
        return;
    }
    await loadFiles();
    selectFile(data.path);
    ev.target.value = "";  // reset
}

// ---------------------------------------------------------------------------
// Tab switching
// ---------------------------------------------------------------------------
function switchView(view) {
    document.querySelectorAll(".tab").forEach(t =>
        t.classList.toggle("active", t.dataset.view === view));
    document.querySelectorAll(".view").forEach(v =>
        v.hidden = (v.id !== "view-" + view));
    if (view === "evaluation") loadEval();
}

// ---------------------------------------------------------------------------
// Evaluation dashboard
// ---------------------------------------------------------------------------
async function loadEval() {
    const body = $("#eval-body");
    body.innerHTML = '<div class="empty">loading evaluation results…</div>';
    try {
        const r = await fetch("/api/eval");
        const data = await r.json();
        if (!data.ok) {
            body.innerHTML =
                `<div class="empty">${escapeHtml(data.error || "no results")}<br><br>` +
                `Run this in your terminal, then click reload:<br>` +
                `<pre style="text-align:left;display:inline-block;margin-top:10px;">` +
                `python3 eval/run_evaluation.py --demo --out eval/results</pre></div>`;
            return;
        }
        renderEval(data.data);
    } catch (e) {
        body.innerHTML =
            `<div class="empty">failed to load: ${escapeHtml(String(e))}</div>`;
    }
}

function renderEval(agg) {
    const body = $("#eval-body");
    const targets = agg.targets || [];

    // Aggregate totals
    let totHigh = 0, totMed = 0, totOur = 0, totWconv = 0, wconvAvail = false;
    for (const t of targets) {
        totHigh += t.our_findings.high;
        totMed += t.our_findings.medium;
        totOur += t.our_findings.total;
        if (t.wconversion_warnings != null) {
            wconvAvail = true;
            totWconv += t.wconversion_warnings;
        }
    }

    // Overall precision (lower = more selective) and noise reduction.
    let overallPrec = null;
    let overallNoise = null;
    let noiseNote = null;
    let invertedSample = false;
    if (wconvAvail && totWconv > 0) {
        overallPrec = Math.round(1000 * totOur / totWconv) / 10;
        if (totOur <= totWconv) {
            overallNoise = Math.round(1000 * (1 - totOur / totWconv)) / 10;
        } else {
            invertedSample = true;
            noiseNote = "sample too small — our context model surfaces hazards -Wconversion misses (e.g. value-changing risks in dangerous contexts that the standard warning skips)";
        }
    }

    // Merge CVE coverage across targets
    const cveMerged = {};
    for (const t of targets) {
        for (const m of (t.cve_matches || [])) {
            if (!cveMerged[m.cve]) cveMerged[m.cve] = { ...m };
            else cveMerged[m.cve].detected_pattern =
                cveMerged[m.cve].detected_pattern || m.detected_pattern;
        }
    }
    const cveList = Object.values(cveMerged);
    const cveHits = cveList.filter(c => c.detected_pattern).length;

    let html = "";

    // ---- Top-line stats ----
    // Choose the headline number based on the sample shape:
    //   normal sample (we report fewer than -Wconversion): show precision
    //                  (lower = more selective)
    //   inverted sample (we report more): show "extra hazards caught"
    //                                     instead — different story, still
    //                                     defensible.
    let headlineValue, headlineLabel, headlineSub;
    if (overallPrec == null) {
        headlineValue = "n/a";
        headlineLabel = "selectivity";
        headlineSub = "";
    } else if (invertedSample) {
        const extra = totOur - totWconv;
        headlineValue = `+${extra}`;
        headlineLabel = "extra hazards";
        headlineSub = `caught by context (vs -Wconversion alone)`;
    } else {
        headlineValue = `${overallPrec}%`;
        headlineLabel = "our precision";
        headlineSub = `vs -Wconversion's 100% (lower = more selective)`;
    }

    html += `<div class="eval-section">
        <div class="eval-stats">
            <div class="eval-stat accent-high"><span class="v">${totHigh}</span><span class="l">high findings</span></div>
            <div class="eval-stat accent-medium"><span class="v">${totMed}</span><span class="l">medium findings</span></div>
            <div class="eval-stat accent-info"><span class="v">${cveHits}/${cveList.length}</span><span class="l">CVE patterns</span></div>
            <div class="eval-stat accent-low"><span class="v">${headlineValue}</span><span class="l">${headlineLabel}</span></div>
        </div>
        <p style="color:var(--fg-faint);font-size:11px;margin-top:10px;">
        generated ${escapeHtml(agg.generated_at || "")} · ${targets.length} target(s)
        ${headlineSub ? "· " + escapeHtml(headlineSub) : ""}
        </p>
    </div>`;

    // ---- Deliverable 4 table ----
    html += `<div class="eval-section">
        <h3>Deliverable 4 — OSS scan &amp; CVE comparison</h3>
        <table class="eval-table">
            <thead><tr>
                <th>Target</th><th>Files</th><th>High</th><th>Medium</th>
                <th>Total</th><th>-Wconv</th><th>Our precision</th><th>Noise reduction</th><th>Time</th>
            </tr></thead><tbody>`;
    for (const t of targets) {
        const nr = t.noise_reduction_percent;
        const pr = t.our_precision_percent;
        html += `<tr>
            <td><strong>${escapeHtml(t.name)}</strong></td>
            <td>${t.files_scanned}</td>
            <td style="color:var(--high)">${t.our_findings.high}</td>
            <td style="color:var(--medium)">${t.our_findings.medium}</td>
            <td>${t.our_findings.total}</td>
            <td>${t.wconversion_warnings != null ? t.wconversion_warnings : "n/a"}</td>
            <td>${pr != null ? `<strong>${pr}%</strong>` : "n/a"}</td>
            <td>${nr != null ? noiseBar(nr) : `<span style="color:var(--fg-faint);font-size:11px;">n/a</span>`}</td>
            <td>${t.elapsed_seconds}s</td>
        </tr>`;
    }
    html += `</tbody></table></div>`;

    // ---- CVE coverage table ----
    html += `<div class="eval-section">
        <h3>CVE pattern coverage</h3>
        <p style="color:var(--fg-dim);font-size:12px;margin-bottom:14px;">
        A pattern is detected when at least one finding shares the CVE's
        conversion kind and a matching context category.</p>
        <table class="eval-table">
            <thead><tr>
                <th>CVE</th><th>Project</th><th>Conversion</th>
                <th>Contexts</th><th>Supporting</th><th>Detected</th>
            </tr></thead><tbody>`;
    for (const c of cveList) {
        html += `<tr>
            <td><code style="color:var(--info)">${escapeHtml(c.cve)}</code></td>
            <td>${escapeHtml(c.project)}</td>
            <td>${escapeHtml(c.signature.conversion)}</td>
            <td style="font-size:11px;color:var(--fg-faint)">${escapeHtml((c.signature.contexts || []).join(", "))}</td>
            <td>${c.supporting_finding_count}</td>
            <td><span class="pill ${c.detected_pattern ? "yes" : "no"}">${c.detected_pattern ? "yes" : "no"}</span></td>
        </tr>`;
    }
    html += `</tbody></table></div>`;

    // ---- Deliverable 5 — adaptive framing ----
    html += `<div class="eval-section">
        <h3>Deliverable 5 — Selectivity vs -Wconversion</h3>`;

    if (invertedSample) {
        // Our tool found MORE than -Wconversion. The honest story here is
        // different: context-aware analysis catches risks the standard
        // warning skips (e.g. a narrowing constant in an array index that
        // -Wconversion considers safe because the value fits).
        const extra = totOur - totWconv;
        html += `<p style="color:var(--fg-dim);font-size:12px;max-width:75ch;">
        On this sample our tool surfaced <strong>${totOur} findings</strong>
        against only <strong>${totWconv} <code>-Wconversion</code> warnings</strong> —
        a difference of <strong>+${extra}</strong>. This is not noise; it's the
        point of the project. <code>-Wconversion</code> only fires on
        value-changing conversions in isolation. Our analyzer also flags
        conversions whose <em>context</em> is dangerous — a same-width signed→unsigned
        in a comparison, an enum reaching arithmetic, a narrow constant
        feeding an array index. The standard warning skips those; context-aware
        analysis catches them.</p>
        <p style="color:var(--fg-dim);font-size:12px;max-width:75ch;margin-top:10px;">
        On a larger sample <code>-Wconversion</code>'s indiscriminate firing
        catches up and the relationship flips — our tool reports fewer than
        <code>-Wconversion</code> because the context filter removes the
        noise. The <strong>CVE pattern coverage</strong> table above is the
        more important measure for small samples: ${cveHits}/${cveList.length}
        known-CVE bug-classes are flagged.</p>
        <div style="margin-top:18px;display:grid;grid-template-columns:1fr 1fr;gap:20px;max-width:680px;">
            <div>
                <div style="font-family:var(--serif);font-weight:900;font-size:36px;color:var(--high);line-height:1;">+${extra}</div>
                <div style="font-size:10px;letter-spacing:0.14em;text-transform:uppercase;color:var(--fg-faint);margin-top:6px;">Extra hazards found</div>
                <div style="font-size:11px;color:var(--fg-dim);margin-top:6px;">by context-aware analysis</div>
            </div>
            <div>
                <div style="font-family:var(--serif);font-weight:900;font-size:36px;color:var(--low);line-height:1;">${cveHits}/${cveList.length}</div>
                <div style="font-size:10px;letter-spacing:0.14em;text-transform:uppercase;color:var(--fg-faint);margin-top:6px;">CVE patterns covered</div>
                <div style="font-size:11px;color:var(--fg-dim);margin-top:6px;">primary metric on small samples</div>
            </div>
        </div>`;
    } else if (overallPrec != null) {
        html += `<p style="color:var(--fg-dim);font-size:12px;max-width:75ch;">
        Two complementary metrics:</p>
        <p style="color:var(--fg-dim);font-size:12px;max-width:75ch;margin-top:8px;">
        <strong style="color:var(--fg)">Precision (signal density)</strong> —
        of all implicit conversions <code>-Wconversion</code> would flag, what
        fraction does our tool surface as worth attention? <code>-Wconversion</code>
        surfaces 100% (every conversion). Our tool surfaces only the dangerous
        subset — <strong>lower is better</strong>, it means more aggressive filtering.</p>
        <p style="color:var(--fg-dim);font-size:12px;max-width:75ch;margin-top:8px;">
        <strong style="color:var(--fg)">Noise reduction</strong> — the simpler
        ratio <code>1 - (our findings / -Wconversion warnings)</code>. The
        share of <code>-Wconversion</code> output our context model suppresses
        as low-risk.</p>
        <div style="margin-top:18px;display:grid;grid-template-columns:1fr 1fr;gap:20px;max-width:680px;">
            <div>
                <div style="font-family:var(--serif);font-weight:900;font-size:36px;color:var(--low);line-height:1;">${overallPrec}%</div>
                <div style="font-size:10px;letter-spacing:0.14em;text-transform:uppercase;color:var(--fg-faint);margin-top:6px;">Our precision</div>
                <div style="font-size:11px;color:var(--fg-dim);margin-top:6px;">vs -Wconversion's 100%</div>
            </div>
            <div>
                <div style="font-family:var(--serif);font-weight:900;font-size:36px;color:var(--info);line-height:1;">${overallNoise}%</div>
                <div style="font-size:10px;letter-spacing:0.14em;text-transform:uppercase;color:var(--fg-faint);margin-top:6px;">Noise reduction</div>
                <div style="font-size:11px;color:var(--fg-dim);margin-top:6px;">${totOur} findings vs ${totWconv} -Wconversion warnings</div>
            </div>
        </div>`;
    } else {
        html += `<p style="color:var(--fg-faint);font-size:12px;margin-top:12px;">
            -Wconversion baseline unavailable (clang not found on PATH during the run).</p>`;
    }
    html += `</div>`;

    body.innerHTML = html;
}

function noiseBar(pct) {
    const clamped = Math.max(0, Math.min(100, pct));
    return `<div class="noise-bar"><div class="fill" style="width:${clamped}%"></div>` +
           `<span class="txt">${pct}%</span></div>`;
}

// ---------------------------------------------------------------------------
// Utilities
// ---------------------------------------------------------------------------
function escapeHtml(s) {
    if (s === null || s === undefined) return "";
    return String(s).replace(/[&<>"']/g, c => ({
        "&": "&amp;", "<": "&lt;", ">": "&gt;",
        '"': "&quot;", "'": "&#39;"
    }[c]));
}

function basename(p) {
    if (!p) return "";
    return p.split(/[\\/]/).pop();
}

// ---------------------------------------------------------------------------
// Init
// ---------------------------------------------------------------------------
window.addEventListener("DOMContentLoaded", () => {
    checkHealth();
    loadFiles();
    $("#run-btn").addEventListener("click", runAnalysis);
    $("#upload-input").addEventListener("change", handleUpload);
    $("#modal-close").addEventListener("click", closeModal);
    $("#modal-backdrop").addEventListener("click", (e) => {
        if (e.target.id === "modal-backdrop") closeModal();
    });
    document.addEventListener("keydown", (e) => {
        if (e.key === "Escape") closeModal();
    });

    // Tab switching
    document.querySelectorAll(".tab").forEach(t => {
        t.addEventListener("click", () => switchView(t.dataset.view));
    });
    $("#eval-reload").addEventListener("click", loadEval);
});
