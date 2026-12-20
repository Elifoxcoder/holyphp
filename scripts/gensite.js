#!/usr/bin/env node
/* scripts/gensite.js — generates the structured parts of hphp.ch from their
 * sources. Run after scripts/gendocs.js (ship.sh does both).
 *
 *   docs/libraries/index.html            library hub: popular, search, all
 *   docs/libraries/<name>/index.html     one page per library, four tabs
 *   docs/docs.html                       documentation with topic tabs
 *   docs/lib-<name>.html                 redirects from the old URLs
 *
 * Sources:
 *   packages/lib/<name>/hphp.json        name, version, description, require
 *   docs/libraries/src/<name>.html       <section data-tab="overview|documentation|examples">
 *   LIBS below                           category, tagline, tags, popularity
 *   docs/lang.html, docs/builtins.html, docs/cli.html, docs/pkg.html,
 *   docs/libraries/src/_sqlite.html      documentation tabs
 */
"use strict";
const fs = require("fs");
const path = require("path");

const ROOT = path.join(__dirname, "..");
const DOCS = path.join(ROOT, "docs");
const LIBDIR = path.join(ROOT, "packages", "lib");
const SRC = path.join(DOCS, "libraries", "src");
const COMMUNITY_FILE = path.join(DOCS, "libraries", "community.json");
const BUNDLED_FILE = path.join(LIBDIR, "bundled.txt");
const BUNDLED_SET = new Set(
  fs.existsSync(BUNDLED_FILE)
    ? fs.readFileSync(BUNDLED_FILE, "utf8")
        .split(/\r?\n/)
        .map((l) => l.replace(/#.*/, "").trim())
        .filter(Boolean)
    : []
);

/* Libraries that are not part of the language core. `rank` orders the
 * "Popular" row (lower first). Built-in modules such as SQLite are language
 * features and live in the documentation, not here. */
const LIBS = {
  http:      { rank: 1,  cat: "Web & networking", glyph: "↔",  tagline: "Router, requests and responses, and a small HTTP server.", tags: ["web", "server", "router", "rest", "json", "api"] },
  async:     { rank: 2,  cat: "Web & networking", glyph: "⟳",  tagline: "One event loop for timers, sockets, TCP servers and HTTP.", tags: ["event loop", "timers", "sockets", "tcp", "non-blocking"] },
  testing:   { rank: 3,  cat: "Tooling & CLI",    glyph: "✓",  tagline: "Assertions for hphp test with readable failure messages.", tags: ["test", "assert", "unit tests", "tdd"] },
  cli:       { rank: 4,  cat: "Tooling & CLI",    glyph: ">_", tagline: "Arguments, questions, tables, progress bars and colors.", tags: ["terminal", "console", "arguments", "flags", "ansi"] },
  thread:    { rank: 5,  cat: "Concurrency",      glyph: "∥",  tagline: "OS threads, channels, mutexes and a worker pool.", tags: ["threads", "parallel", "channels", "pool", "mutex"] },
  dotenv:    { rank: 6,  cat: "Tooling & CLI",    glyph: "⚙",  tagline: "Configuration from .env files and the environment.", tags: ["config", "environment", "settings", ".env"] },
  websocket: { rank: 7,  cat: "Web & networking", glyph: "⇄",  tagline: "WebSocket servers: handshake, frames, chat-style broadcasting.", tags: ["websocket", "realtime", "chat", "push"] },
  holyui:    { rank: 8,  cat: "Desktop",          glyph: "▣",  tagline: "JavaFX-inspired scenes and controls for Linux and Windows.", tags: ["gui", "desktop", "linux", "gtk", "windows", "widgets"] },
  html:      { rank: 9,  cat: "Desktop",          glyph: "</>", tagline: "Parse HTML and CSS, lay out and paint documents.", tags: ["html", "css", "layout", "dom", "render"] },
  ansi:        { rank: 10, cat: "Tooling & CLI",       glyph: ">_",  tagline: "Terminal ANSI colors, 256-color & RGB styling, stripping and progress bars.", tags: ["terminal", "color", "rgb", "progress", "styling", "escape"] },
  base32:      { rank: 11, cat: "Security & encoding", glyph: "B32", tagline: "RFC 4648 Base32, Crockford Base32 and Base58 encoders and decoders.", tags: ["encode", "decode", "base58", "crockford", "rfc4648"] },
  bitset:      { rank: 12, cat: "Data structures",     glyph: "01",  tagline: "Compact bitflags and bit-array manipulation with popcount and bitwise ops.", tags: ["bits", "flags", "popcount", "bitwise", "binary"] },
  bloom:       { rank: 13, cat: "Data structures",     glyph: "◈",   tagline: "Space-efficient probabilistic Bloom filter with capacity-based sizing.", tags: ["probabilistic", "filter", "membership", "hash", "cache"] },
  checksum:    { rank: 14, cat: "Security & encoding", glyph: "#",   tagline: "CRC-32, Adler-32, FNV-1a, DJB2 and Luhn checksums and non-crypto hashes.", tags: ["crc32", "adler32", "fnv1a", "djb2", "luhn", "hash"] },
  cipher:      { rank: 15, cat: "Security & encoding", glyph: "⚷",   tagline: "ROT13, Caesar, Vigenere, repeating-key XOR, Atbash and constant-time compare.", tags: ["rot13", "caesar", "vigenere", "xor", "atbash", "crypto"] },
  cliargs:     { rank: 16, cat: "Tooling & CLI",       glyph: "--",  tagline: "CLI argument and flag parser with auto-generated help and validation.", tags: ["flags", "options", "argv", "getopt", "terminal", "help"] },
  collections: { rank: 17, cat: "Data structures",     glyph: "[]",  tagline: "Fluent collection and array pipeline utilities for HolyPHP.", tags: ["array", "pipeline", "map", "filter", "reduce", "groupby", "chunk"] },
  color:       { rank: 18, cat: "Math, time & IDs",    glyph: "◉",   tagline: "Color parsing, RGB/HSL/Hex conversion, manipulation and WCAG contrast.", tags: ["rgb", "hsl", "hex", "wcag", "contrast", "palette", "css"] },
  cron:        { rank: 19, cat: "Math, time & IDs",    glyph: "⏱",   tagline: "5-field cron expression parser, matcher, human describer and next-match finder.", tags: ["schedule", "timer", "crontab", "next", "time"] },
  csv:         { rank: 20, cat: "Data formats",        glyph: ",",   tagline: "RFC 4180 CSV parser and writer with headers, custom delimiters and escaping.", tags: ["spreadsheet", "tsv", "rows", "table", "parse", "serialize"] },
  datetime:    { rank: 21, cat: "Math, time & IDs",    glyph: "◷",   tagline: "HDateTime class with ISO-8601 parsing, formatting, arithmetic and relative time.", tags: ["date", "time", "iso8601", "duration", "calendar", "relative"] },
  di:          { rank: 22, cat: "Application & logic", glyph: "⊕",   tagline: "Dependency injection and service container with singletons and cycle detection.", tags: ["container", "ioc", "singleton", "transient", "services"] },
  diff:        { rank: 23, cat: "Text & strings",      glyph: "±",   tagline: "Line-by-line LCS text diffing with unified diff output and change stats.", tags: ["patch", "lcs", "unified", "compare", "text"] },
  envfile:     { rank: 24, cat: "Data formats",        glyph: ".e",  tagline: ".env parser, validator and config container with interpolation and typed getters.", tags: ["dotenv", "config", "environment", "settings", "parse"] },
  event:       { rank: 25, cat: "Application & logic", glyph: "⚡",  tagline: "EventEmitter / pub-sub event bus with once and wildcard listeners.", tags: ["pubsub", "emitter", "bus", "listeners", "hooks", "observer"] },
  format:      { rank: 26, cat: "Text & strings",      glyph: "%",   tagline: "Human-readable formatters for byte sizes, durations, numbers, percentages and currency.", tags: ["bytes", "duration", "currency", "number", "percent", "human"] },
  fsm:         { rank: 27, cat: "Application & logic", glyph: "→",   tagline: "Finite State Machine builder with transitions, history and enter/exit hooks.", tags: ["state", "machine", "workflow", "transitions", "automaton"] },
  fuzzy:       { rank: 28, cat: "Text & strings",      glyph: "≈",   tagline: "Fuzzy string matching, Levenshtein distance, similarity scoring and ranked search.", tags: ["levenshtein", "search", "similarity", "autocomplete", "distance"] },
  glob:        { rank: 29, cat: "Text & strings",      glyph: "*",   tagline: "Glob pattern matcher supporting *, ?, **, character classes and brace alternation.", tags: ["wildcard", "pattern", "path", "match", "files"] },
  graph:       { rank: 30, cat: "Data structures",     glyph: "☍",   tagline: "Directed/undirected weighted graph with BFS, DFS, Dijkstra, toposort and cycles.", tags: ["bfs", "dfs", "dijkstra", "shortest path", "topological", "nodes"] },
  heap:        { rank: 31, cat: "Data structures",     glyph: "△",   tagline: "Binary MinHeap, MaxHeap and PriorityQueue data structures.", tags: ["priority", "queue", "minheap", "maxheap", "tree"] },
  ini:         { rank: 32, cat: "Data formats",        glyph: "[=]", tagline: "INI configuration parser and writer with sections, comments and typed getters.", tags: ["config", "sections", "settings", "parse", "serialize"] },
  jwt:         { rank: 33, cat: "Security & encoding", glyph: "JWT", tagline: "JSON Web Token HS256 encoder, decoder and verifier with pure-HolyPHP SHA-256.", tags: ["auth", "token", "hs256", "hmac", "bearer", "security"] },
  lexer:       { rank: 34, cat: "Tooling & CLI",       glyph: "::",  tagline: "Rule-based tokenizer and lexer builder with line/column tracking and syntax errors.", tags: ["tokenizer", "parser", "compiler", "tokens", "dsl"] },
  logger:      { rank: 35, cat: "Tooling & CLI",       glyph: "≡",   tagline: "Structured leveled logger with text/JSON formatters, context fields and sinks.", tags: ["log", "json", "debug", "info", "warn", "error", "observability"] },
  lru:         { rank: 36, cat: "Data structures",     glyph: "↺",   tagline: "Fixed-capacity LRU cache with hit/miss statistics and optional TTL expiration.", tags: ["cache", "ttl", "eviction", "memoize", "memory"] },
  markdown:    { rank: 37, cat: "Data formats",        glyph: "M↓",  tagline: "Markdown-to-HTML converter supporting headings, code blocks, lists, links and escaping.", tags: ["md", "html", "render", "convert", "docs"] },
  password:    { rank: 38, cat: "Security & encoding", glyph: "***", tagline: "Password strength analyzer, configurable generator and passphrase generator.", tags: ["auth", "entropy", "passphrase", "strength", "generator"] },
  plural:      { rank: 39, cat: "Text & strings",      glyph: "+s",  tagline: "English pluralize/singularize engine with irregulars, count formatting and ordinals.", tags: ["inflect", "singular", "ordinal", "english", "grammar"] },
  ratelimit:   { rank: 40, cat: "Web & networking",    glyph: "⊘",   tagline: "Token bucket and sliding-window rate limiters with per-key tracking.", tags: ["throttle", "bucket", "quota", "api", "limiter"] },
  retry:       { rank: 41, cat: "Application & logic", glyph: "↻",   tagline: "Retry and circuit breaker utilities with exponential backoff and state management.", tags: ["backoff", "circuit breaker", "resilience", "fault", "network"] },
  ringbuffer:  { rank: 42, cat: "Data structures",     glyph: "◎",   tagline: "Fixed-size circular buffer (RingBuffer) for streaming data and sliding windows.", tags: ["circular", "queue", "stream", "window", "fifo"] },
  router:      { rank: 43, cat: "Web & networking",    glyph: "/:",  tagline: "HTTP/path URL router with named params, wildcards, route groups and 404/405.", tags: ["http", "routes", "dispatch", "rest", "api", "web"] },
  sanitize:    { rank: 44, cat: "Application & logic", glyph: "✦",   tagline: "Input sanitization for HTML, filenames, paths, SQL identifiers and whitespace.", tags: ["xss", "escape", "clean", "security", "input", "path"] },
  semver:      { rank: 45, cat: "Application & logic", glyph: "v2",  tagline: "Semantic Versioning (SemVer 2.0.0) parser, comparator, bumper and range matcher.", tags: ["version", "range", "bump", "compare", "release"] },
  set:         { rank: 46, cat: "Data structures",     glyph: "∪",   tagline: "Mathematical Set with union, intersection, difference, subset and equality ops.", tags: ["union", "intersection", "unique", "subset", "math"] },
  stats:       { rank: 47, cat: "Math, time & IDs",    glyph: "σ",   tagline: "Descriptive statistics and math library (mean, median, stddev, percentiles).", tags: ["math", "statistics", "mean", "median", "variance", "percentile"] },
  str:         { rank: 48, cat: "Text & strings",      glyph: "Aa",  tagline: "String helpers for casing, slugging, padding, wrapping, truncation and inspection.", tags: ["camel", "snake", "kebab", "slug", "truncate", "wrap", "case"] },
  table:       { rank: 49, cat: "Tooling & CLI",       glyph: "⊞",   tagline: "ASCII & Unicode terminal table renderer with alignment and border styles.", tags: ["terminal", "ascii", "unicode", "grid", "columns", "cli"] },
  template:    { rank: 50, cat: "Text & strings",      glyph: "{%}", tagline: "Mustache-style template engine with HTML escaping, raw output, conditionals and loops.", tags: ["mustache", "render", "html", "views", "interpolation"] },
  test:        { rank: 51, cat: "Tooling & CLI",       glyph: "☑",   tagline: "Lightweight unit testing and assertion framework with diff-style failure messages.", tags: ["assert", "unit", "spec", "tdd", "runner"] },
  toml:        { rank: 52, cat: "Data formats",        glyph: "[t]", tagline: "TOML parser and serializer with tables, dotted keys, arrays and line-numbered errors.", tags: ["config", "parse", "serialize", "tables", "settings"] },
  totp:        { rank: 53, cat: "Security & encoding", glyph: "2FA", tagline: "RFC 4226 HOTP & RFC 6238 TOTP 2FA generator with Base32 and otpauth URIs.", tags: ["hotp", "otp", "mfa", "authenticator", "auth", "rfc6238"] },
  trie:        { rank: 54, cat: "Data structures",     glyph: "⑂",   tagline: "Prefix tree (Trie) for word insertion, lookup, deletion, prefixes and autocomplete.", tags: ["prefix", "autocomplete", "dictionary", "tree", "search"] },
  url:         { rank: 55, cat: "Web & networking",    glyph: "://", tagline: "URL parser, builder, query string encoder/decoder, percent-encoding and path joiner.", tags: ["uri", "query", "http", "encode", "parse", "path"] },
  uuid:        { rank: 56, cat: "Math, time & IDs",    glyph: "ID",  tagline: "UUID v4, UUID v7, NIL UUID and ULID generator, validator and formatter.", tags: ["ulid", "guid", "identifier", "random", "unique"] },
  validate:    { rank: 57, cat: "Application & logic", glyph: "✔",   tagline: "Declarative schema and input validator with structured per-field error messages.", tags: ["schema", "rules", "form", "input", "email", "check"] },
  xml:         { rank: 58, cat: "Data formats",        glyph: "<x>", tagline: "Lightweight XML parser, DOM builder, serializer and query helper with entity escaping.", tags: ["dom", "markup", "parse", "serialize", "rss", "svg"] },
  yaml:        { rank: 59, cat: "Data formats",        glyph: "y:",  tagline: "YAML subset parser and emitter with nested mappings, sequences and syntax errors.", tags: ["config", "parse", "emit", "mappings", "sequences"] },
  mathx:       { rank: 60, cat: "Math, time & IDs",    glyph: "∑",   tagline: "Small integer math helpers (clampi, sqi).", tags: ["math", "clamp", "square", "integer"] },
};
const LEGACY_REDIRECTS = new Set(["http", "async", "testing", "cli", "thread", "dotenv", "websocket", "html"]);
/* Folders in packages/lib that are programs, not libraries: they ship with
 * the compiler but are documented as tools. name -> where their docs live. */
const NOT_LIBRARIES = {
  ide: { href: "docs.html#holyide", title: "HolyIDE", src: "_holyide.html" },
};
const POPULAR = 6;

const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
const read = (p) => fs.readFileSync(p, "utf8");
const write = (p, s) => { fs.mkdirSync(path.dirname(p), { recursive: true }); fs.writeFileSync(p, s); };
const mainOf = (html) => {
  const a = html.indexOf("<main"), b = html.lastIndexOf("</main>");
  if (a < 0 || b < 0) return html;
  return html.slice(html.indexOf(">", a) + 1, b);
};
const slug = (s) => s.toLowerCase().replace(/&amp;/g, "and").replace(/<[^>]+>/g, "").replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "");

/* ---------------- shared page shell ---------------- */

function page({ title, description, base, canonical, body, extraHead = "", script = "" }) {
  return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<script>try{document.documentElement.dataset.theme=localStorage.getItem("hphp-theme")==="dark"?"dark":"light"}catch(e){document.documentElement.dataset.theme="light"}</script>
<title>${esc(title)}</title>
<meta name="description" content="${esc(description)}">
<link rel="canonical" href="https://hphp.ch/${canonical}">
<link rel="stylesheet" href="${base}assets/style.css?v=7">
<link rel="stylesheet" href="${base}assets/pages.css?v=3">${extraHead}
</head>
<body><script src="${base}assets/nav.html.js?v=5"></script>
<!-- generated by scripts/gensite.js — edit the sources, not this file -->
${body}
<footer class="site-footer">HolyPHP · Open source language and toolchain · <a href="${base}development.html">Development</a> · <a href="https://github.com/Elifoxcoder/holyphp" target="_blank" rel="noopener">GitHub</a></footer>
<script src="${base}assets/site.js?v=4"></script><script src="${base}assets/theme.js?v=1"></script>${script}
</body></html>
`;
}

/* Tabs: buttons switch panels; the hash keeps the tab (#documentation).
 * Without JavaScript every panel is shown one after another. */
const TABS_JS = `
<script>
(function () {
  var root = document.querySelector("[data-tabs]");
  if (!root) return;
  var buttons = root.querySelectorAll("[data-tab-button]");
  var panels = root.querySelectorAll("[data-tab-panel]");
  var docRoot = root.querySelector("[data-lib-docs]");
  var docBtns = docRoot ? docRoot.querySelectorAll("[data-doc-btn]") : [];
  var docPanes = docRoot ? docRoot.querySelectorAll("[data-doc-pane]") : [];
  var docSide = docRoot ? docRoot.querySelector(".lib-doc-side") : null;
  var docToggle = docRoot ? docRoot.querySelector(".lib-doc-toggle") : null;
  var activeDocId = docPanes.length ? docPanes[0].getAttribute("data-doc-pane") : "";
  root.classList.add("tabs-ready");

  function showDoc(id, push) {
    if (!docPanes.length) return;
    var hit = null;
    docPanes.forEach(function (p) { if (p.getAttribute("data-doc-pane") === id) hit = id; });
    if (!hit) hit = docPanes[0].getAttribute("data-doc-pane");
    activeDocId = hit;
    docPanes.forEach(function (p) { p.hidden = p.getAttribute("data-doc-pane") !== hit; });
    docBtns.forEach(function (b) {
      var on = b.getAttribute("data-doc-btn") === hit;
      b.classList.toggle("active", on);
      b.setAttribute("aria-current", on ? "page" : "false");
    });
    if (docSide) docSide.classList.remove("open");
    if (push) history.replaceState(null, "", "#doc/" + hit);
  }

  function show(name, push) {
    if (name && name.indexOf("doc/") === 0 && docPanes.length) {
      var subId = name.slice(4);
      show("documentation", false);
      showDoc(subId, push);
      return;
    }
    var found = false;
    panels.forEach(function (p) { var on = p.getAttribute("data-tab-panel") === name; p.hidden = !on; if (on) found = true; });
    if (!found) {
      /* an anchor inside a panel (#ex-02-json-api): open that panel, scroll to it */
      var target = name && document.getElementById(name);
      var owner = target && target.closest("[data-tab-panel]");
      if (owner) {
        var pane = target.closest("[data-doc-pane]");
        show(owner.getAttribute("data-tab-panel"), false);
        if (pane) showDoc(pane.getAttribute("data-doc-pane"), false);
        target.scrollIntoView();
        return;
      }
      return show(panels[0].getAttribute("data-tab-panel"), false);
    }
    buttons.forEach(function (b) { var on = b.getAttribute("data-tab-button") === name; b.setAttribute("aria-selected", on ? "true" : "false"); b.classList.toggle("active", on); });
    if (name === "documentation" && docPanes.length) showDoc(activeDocId, false);
    if (push) history.replaceState(null, "", "#" + name);
    var side = document.querySelector(".doc-side");
    if (side) side.classList.remove("open");
  }

  buttons.forEach(function (b) { b.addEventListener("click", function (e) { e.preventDefault(); show(b.getAttribute("data-tab-button"), true); window.scrollTo({ top: 0 }); }); });
  if (docRoot) {
    root.addEventListener("click", function (e) {
      var a = e.target.closest("a[href^='#doc/']");
      if (!a) return;
      e.preventDefault();
      var id = a.getAttribute("href").slice(5);
      show("documentation", false);
      showDoc(id, true);
      var top = docRoot.getBoundingClientRect().top + window.scrollY - 76;
      window.scrollTo({ top: Math.max(0, top), behavior: "smooth" });
    });
    if (docToggle && docSide) {
      docToggle.addEventListener("click", function () { docSide.classList.toggle("open"); });
    }
    var filterInput = docRoot.querySelector(".lib-doc-filter input");
    if (filterInput) {
      filterInput.addEventListener("input", function () {
        var q = filterInput.value.trim().toLowerCase();
        docBtns.forEach(function (b) {
          var hay = (b.getAttribute("data-doc-search") || b.textContent || "").toLowerCase();
          b.hidden = q !== "" && hay.indexOf(q) < 0;
        });
        docRoot.querySelectorAll(".lib-doc-group").forEach(function (g) {
          var any = false;
          g.querySelectorAll("[data-doc-btn]").forEach(function (b) { if (!b.hidden) any = true; });
          g.hidden = !any;
        });
      });
    }
  }
  window.addEventListener("hashchange", function () { show(location.hash.slice(1), false); });
  show(location.hash.slice(1) || panels[0].getAttribute("data-tab-panel"), false);
  window.__showTab = show;
})();
</script>`;

/* ---------------- libraries ---------------- */

function loadTabs(src) {
  if (!fs.existsSync(src)) throw new Error(`gensite: ${src} missing (write the library page source)`);
  const tabs = {};
  const text = read(src);
  for (const m of text.matchAll(/<section data-tab="([a-z]+)">([\s\S]*?)<\/section>/g)) tabs[m[1]] = m[2].trim();
  for (const t of ["overview", "documentation", "examples"])
    if (!tabs[t]) throw new Error(`gensite: ${src} has no <section data-tab="${t}">`);
  return tabs;
}

function loadLibraries() {
  const firstParty = [];
  for (const name of Object.keys(LIBS)) {
    const mf = path.join(LIBDIR, name, "hphp.json");
    const src = path.join(SRC, `${name}.html`);
    if (!fs.existsSync(mf)) throw new Error(`gensite: ${mf} missing`);
    const manifest = JSON.parse(read(mf));
    firstParty.push({
      name,
      source: BUNDLED_SET.has(name) ? "bundled" : "official",
      ...LIBS[name],
      version: manifest.version,
      description: manifest.description || "",
      author: manifest.author || "HolyPHP",
      require: manifest.require || {},
      entry: manifest.entry,
      tabs: loadTabs(src),
    });
  }
  /* every first-party library needs an entry above, so none is left without a page */
  for (const d of fs.readdirSync(LIBDIR)) {
    if (fs.existsSync(path.join(LIBDIR, d, "hphp.json")) && !LIBS[d] && !NOT_LIBRARIES[d])
      throw new Error(`gensite: packages/lib/${d} has no entry in LIBS or NOT_LIBRARIES (scripts/gensite.js)`);
  }
  firstParty.sort((a, b) => a.rank - b.rank);

  const community = [];
  if (fs.existsSync(COMMUNITY_FILE)) {
    const items = JSON.parse(read(COMMUNITY_FILE));
    for (const c of items) {
      if (LIBS[c.name] || NOT_LIBRARIES[c.name]) continue;
      const src = path.join(SRC, `${c.name}.html`);
      community.push({
        name: c.name,
        source: "community",
        rank: 1000,
        cat: c.cat,
        glyph: c.glyph,
        tagline: c.tagline,
        tags: c.tags || [],
        version: c.version || "1.0.0",
        description: c.description || c.tagline || "",
        author: c.author || "",
        require: c.require || {},
        entry: c.entry || `${c.name}.hphp`,
        tabs: loadTabs(src),
      });
    }
    community.sort((a, b) => a.name.localeCompare(b.name));
  }

  return [...firstParty, ...community];
}

function installTab(lib) {
  const deps = Object.keys(lib.require);
  const depNote = deps.length
    ? `<p>It needs ${deps.map((d) => `<a href="../${d}/">${d}</a>`).join(", ")}; <code>hphp install</code> adds ${deps.length === 1 ? "it" : "them"} automatically.</p>`
    : "";
  if (lib.source === "community") {
    const authorRow = lib.author ? `\n  <tr><th>Author</th><td>${esc(lib.author)}</td></tr>` : "";
    return `<h2>In a project</h2>
<p>Inside a project (a folder with <code>hphp.yaml</code>, see <a href="../../pkg.html">Projects &amp; packages</a>):</p>
<pre><code class="bash">hphp install ${lib.name}</code></pre>
<p>This downloads <code>${esc(lib.name)}</code> from the community registry (<code>http://hphp.ch:8930</code>), shows a permission summary for review, adds it to <code>hphp.yaml</code>, installs it into <code>.hphp/packages/${lib.name}/</code> and pins its checksum in <code>hphp.lock</code>:</p>
<pre><code class="yaml">require:
  ${lib.name}: "^${lib.version.split(".").slice(0, 2).join(".")}"</code></pre>
${depNote}
<h2>Outside a project</h2>
<pre><code class="bash">hphp pkg install ${lib.name}      # install globally into $HPHP_HOME/packages
hphp create myapp                 # or start a project, then: hphp install ${lib.name}</code></pre>
<h2>Use it</h2>
<pre><code class="hphp">import "${lib.name}";</code></pre>
<p>In non-interactive environments (CI), pass <code>--trust</code> to accept a community package without prompting (<code>hphp install --trust</code>). See <a href="../../pkg.html">Official and community packages</a>.</p>
<table>
  <tr><th>Package</th><td><code>${lib.name}</code></td></tr>
  <tr><th>Version</th><td>${esc(lib.version)}</td></tr>
  <tr><th>Source</th><td>Community registry (<code>http://hphp.ch:8930</code>)</td></tr>${authorRow}
  <tr><th>Entry file</th><td><code>${esc(lib.entry || lib.name + ".hphp")}</code></td></tr>
</table>`;
  }
  if (lib.source === "official") {
    return `<h2>In a project</h2>
<p>Inside a project (a folder with <code>hphp.yaml</code>, see <a href="../../pkg.html">Projects &amp; packages</a>):</p>
<pre><code class="bash">hphp install ${lib.name}</code></pre>
<p>This downloads the official <code>${esc(lib.name)}</code> library from the HolyPHP registry (<code>http://hphp.ch:8930</code>) ${lib.name === "holyui" ? "(older compilers may ask for review)," : "without a community-trust prompt,"} adds it to <code>hphp.yaml</code>, installs it into <code>.hphp/packages/${lib.name}/</code> and pins its checksum in <code>hphp.lock</code>:</p>
<pre><code class="yaml">require:
  ${lib.name}: "^${lib.version.split(".").slice(0, 2).join(".")}"</code></pre>
${depNote}
<h2>Outside a project</h2>
<pre><code class="bash">hphp pkg install ${lib.name}      # install globally into $HPHP_HOME/packages
hphp create myapp                 # or start a project, then: hphp install ${lib.name}</code></pre>
<h2>Use it</h2>
<pre><code class="hphp">import "${lib.name}";</code></pre>
<p>${esc(lib.name)} is a first-party <b>official</b> library maintained with HolyPHP. Its name is reserved on the registry so community packages cannot replace it.</p>
<table>
  <tr><th>Package</th><td><code>${lib.name}</code></td></tr>
  <tr><th>Version</th><td>${esc(lib.version)}</td></tr>
  <tr><th>Source</th><td>Official HolyPHP registry (<code>http://hphp.ch:8930</code>)</td></tr>
  <tr><th>Entry file</th><td><code>${esc(lib.entry || lib.name + ".hphp")}</code></td></tr>
  <tr><th>Repository</th><td><a href="https://github.com/Elifoxcoder/holyphp/tree/main/packages/lib/${lib.name}" target="_blank" rel="noopener">packages/lib/${lib.name} ↗</a></td></tr>
</table>`;
  }
  return `<h2>In a project</h2>
<p>Inside a project (a folder with <code>hphp.yaml</code>, see <a href="../../pkg.html">Projects &amp; packages</a>):</p>
<pre><code class="bash">hphp install ${lib.name}</code></pre>
<p>This adds the library to <code>hphp.yaml</code>, installs it into <code>.hphp/packages/${lib.name}/</code> and pins the exact version in <code>hphp.lock</code>:</p>
<pre><code class="yaml">require:
  ${lib.name}: "^${lib.version.split(".").slice(0, 2).join(".")}"</code></pre>
${depNote}
<h2>Use it</h2>
<pre><code class="hphp">import "${lib.name}";</code></pre>
<p>${esc(lib.name)} is bundled with the compiler, so <code>import "${lib.name}";</code> also works in a single file without installing anything, and <code>hphp install</code> works offline.</p>
<h2>Outside a project</h2>
<pre><code class="bash">hphp install ${lib.name}          # for your user, shared by all scripts
hphp create myapp                 # or start a project, then: hphp install ${lib.name}</code></pre>
<table>
  <tr><th>Package</th><td><code>${lib.name}</code></td></tr>
  <tr><th>Version</th><td>${esc(lib.version)} (follows the compiler)</td></tr>
  <tr><th>Entry file</th><td><code>${esc(lib.entry || lib.name + ".hphp")}</code></td></tr>
  <tr><th>Source</th><td><a href="https://github.com/Elifoxcoder/holyphp/tree/main/packages/lib/${lib.name}" target="_blank" rel="noopener">packages/lib/${lib.name} ↗</a></td></tr>
</table>`;
}

/* Examples are real programs: docs/libraries/examples/<lib>/NN-name.hphp,
 * type-checked by tests/run.sh (group "examples"). Each file starts with
 *
 *   /* Title of the example
 *    *
 *    * One or more paragraphs that explain it.
 *    *
 *    * try: hphp run 01-hello.hphp
 *    * try: curl http://127.0.0.1:8080/
 *    * /
 */
function examplesOf(name) {
  const dir = path.join(DOCS, "libraries", "examples", name);
  if (!fs.existsSync(dir)) return null;
  const files = fs.readdirSync(dir).filter((f) => f.endsWith(".hphp")).sort();
  if (!files.length) return null;
  const out = files.map((f, i) => {
    const src = read(path.join(dir, f)).replace(/\r\n/g, "\n");
    const m = src.match(/^(?:<\?php\s*\n)?\/\*([\s\S]*?)\*\/\n?/);
    let title = f.replace(/^\d+-|\.hphp$/g, "").replace(/-/g, " ");
    let paras = [], tries = [];
    let code = src;
    if (m) {
      const lines = m[1].split("\n").map((l) => l.replace(/^\s*\* ?/, "").replace(/\s+$/, ""));
      while (lines.length && !lines[0].trim()) lines.shift();
      title = lines.shift().trim();
      let cur = [];
      for (const l of lines) {
        if (/^try:\s*/.test(l)) { tries.push(l.replace(/^try:\s*/, "")); continue; }
        if (!l.trim()) { if (cur.length) paras.push(cur.join(" ")); cur = []; continue; }
        cur.push(l.trim());
      }
      if (cur.length) paras.push(cur.join(" "));
      const hasPhp = /^<\?php/.test(src);
      code = (hasPhp ? "<?php\n" : "") + src.slice(m[0].length).replace(/^\n+/, "");
    }
    const inline = (s) => esc(s).replace(/`([^`]+)`/g, "<code>$1</code>");
    const id = `ex-${f.replace(/\.hphp$/, "")}`;
    return `<article class="example" id="${id}">
<h2><span class="example-num">${String(i + 1).padStart(2, "0")}</span>${esc(title)}</h2>
${paras.map((p) => `<p>${inline(p)}</p>`).join("\n")}
<div class="example-file">${esc(f)}</div>
<pre><code class="hphp">${esc(code.trimEnd())}</code></pre>
${tries.length ? `<div class="example-try"><span>Try it</span><pre><code class="bash">${esc(tries.join("\n"))}</code></pre></div>` : ""}
</article>`;
  });
  const toc = files.length > 2 ? `<nav class="example-toc">${files.map((f, i) => {
    const t = (read(path.join(dir, f)).match(/^(?:<\?php\s*\n)?\/\*\s*\n?\s*\*?\s*([^\n]+)/) || [, f])[1].replace(/^\*\s*/, "");
    return `<a href="#ex-${f.replace(/\.hphp$/, "")}">${String(i + 1).padStart(2, "0")} ${esc(t.trim())}</a>`;
  }).join("")}</nav>` : "";
  return `<p class="example-intro">${files.length} complete programs. Every one is type-checked with the compiler before the site is published; copy one into <code>src/</code> of a project (<code>hphp create</code>) and run it.</p>
${toc}
${out.join("\n")}`;
}

function slugifyDoc(s) {
  return String(s || "").replace(/<[^>]+>/g, "").toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "") || "section";
}

function renderLibraryDocs(html) {
  const items = [];
  // 1) Explicit structured articles: <article data-doc="id" data-group="Group" data-title="Title">...</article>
  const explicitRe = /<article\s+data-doc="([^"]+)"(?:\s+data-group="([^"]*)")?(?:\s+data-title="([^"]*)")?(?:\s+data-keywords="([^"]*)")?\s*>([\s\S]*?)<\/article>/g;
  let m;
  while ((m = explicitRe.exec(html)) !== null) {
    const id = m[1].trim();
    const unesc = (x) => x.replace(/&amp;/g, "&").replace(/&lt;/g, "<").replace(/&gt;/g, ">").replace(/&quot;/g, "\"");
    const group = unesc((m[2] || "Reference").trim());
    const title = unesc((m[3] || id).trim());
    const keywords = (m[4] || "").trim();
    const body = m[5].trim();
    items.push({ id, group, title, keywords, body });
  }
  // 2) Fallback: split standard <h2>...</h2> documentation into individual sidebar tabs
  if (!items.length) {
    const h2Re = /<h2(?:\s+id="([^"]*)")?[^>]*>([\s\S]*?)<\/h2>/g;
    const matches = [...html.matchAll(h2Re)];
    if (matches.length >= 2) {
      const seenIds = new Set();
      const intro = html.slice(0, matches[0].index).trim();
      for (let i = 0; i < matches.length; i++) {
        const cur = matches[i];
        const nextIdx = i + 1 < matches.length ? matches[i + 1].index : html.length;
        const rawTitle = cur[2].replace(/<[^>]+>/g, "").trim();
        let id = (cur[1] || slugifyDoc(rawTitle)).trim();
        while (seenIds.has(id)) id += "-" + (i + 1);
        seenIds.add(id);
        const body = (i === 0 && intro ? intro + "\n" : "") + html.slice(cur.index, nextIdx).trim();
        items.push({ id, group: "Sections", title: rawTitle, keywords: "", body });
      }
    }
  }
  if (items.length < 2) return html;

  const groups = [];
  const byGroup = new Map();
  for (const it of items) {
    if (!byGroup.has(it.group)) {
      const arr = [];
      byGroup.set(it.group, arr);
      groups.push([it.group, arr]);
    }
    byGroup.get(it.group).push(it);
  }
  const showFilter = items.length >= 6;
  const sideGroups = groups.map(([g, list]) => `<div class="lib-doc-group">
    <h3>${esc(g)}</h3>
    ${list.map((it) => `<a class="lib-doc-link" href="#doc/${esc(it.id)}" data-doc-btn="${esc(it.id)}" data-doc-search="${esc((it.title + " " + it.group + " " + it.keywords).toLowerCase())}">${esc(it.title)}</a>`).join("\n    ")}
  </div>`).join("\n  ");

  const panes = items.map((it, i) => {
    const prev = i > 0 ? items[i - 1] : null;
    const next = i + 1 < items.length ? items[i + 1] : null;
    const pager = `<nav class="lib-doc-pager" aria-label="Section navigation">
      ${prev ? `<a class="prev" href="#doc/${esc(prev.id)}"><small>← Previous</small><span>${esc(prev.title)}</span></a>` : ""}
      ${next ? `<a class="next" href="#doc/${esc(next.id)}"><small>Next →</small><span>${esc(next.title)}</span></a>` : ""}
    </nav>`;
    return `<div class="lib-doc-pane" data-doc-pane="${esc(it.id)}" id="doc-${esc(it.id)}"${i > 0 ? " hidden" : ""}>
    ${groups.length > 1 ? `<div class="lib-doc-kicker">${esc(it.group)}</div>` : ""}
    ${it.body}
    ${pager}
  </div>`;
  }).join("\n  ");

  return `<div class="lib-doc-shell" data-lib-docs>
  <button type="button" class="lib-doc-toggle">☰ Browse topics (${items.length})</button>
  <div class="lib-doc-layout">
    <aside class="lib-doc-side" aria-label="Documentation topics">
      ${showFilter ? `<div class="lib-doc-filter"><input type="search" placeholder="Filter topics…" autocomplete="off" aria-label="Filter documentation topics"></div>` : ""}
      ${sideGroups}
    </aside>
    <div class="lib-doc-content">
      ${panes}
    </div>
  </div>
</div>`;
}

function libraryPage(lib, all) {
  const tabs = [
    ["overview", "Overview", lib.tabs.overview],
    ["installation", "Installation", installTab(lib)],
    ["documentation", "Documentation", renderLibraryDocs(lib.tabs.documentation)],
    ["examples", "Examples", examplesOf(lib.name) || lib.tabs.examples],
  ];
  const related = all.filter((l) => l.cat === lib.cat && l.name !== lib.name).slice(0, 3);
  const srcLabel = lib.source === "bundled" ? "bundled" : (lib.source === "official" ? "official" : "community");
  const quickCmd = lib.source === "bundled" ? `import "${lib.name}";` : `hphp install ${lib.name}`;
  const body = `<main class="site-page lib-page" data-tabs>
<nav class="crumbs"><a href="../">Libraries</a> <span>/</span> ${esc(lib.name)}</nav>
<header class="lib-head">
  <span class="lib-glyph" aria-hidden="true">${esc(lib.glyph)}</span>
  <div>
    <h1>${esc(lib.name)}</h1>
    <p class="lib-tagline">${esc(lib.tagline)}</p>
    <div class="lib-meta"><span>v${esc(lib.version)}</span><span>${esc(lib.cat)}</span><span class="lib-badge lib-badge-${lib.source}">${srcLabel}</span><code>${esc(quickCmd)}</code></div>
  </div>
</header>
<div class="tab-bar" role="tablist">
${tabs.map(([id, label]) => `  <a href="#${id}" role="tab" data-tab-button="${id}">${label}</a>`).join("\n")}
</div>
${tabs.map(([id, label, html]) => `<section class="tab-panel" data-tab-panel="${id}" role="tabpanel" aria-label="${label}">
<h2 class="tab-title">${label}</h2>
${html}
</section>`).join("\n")}
${related.length ? `<aside class="lib-related"><h3>Related libraries</h3><div class="lib-mini-grid">${related.map((r) => `<a href="../${r.name}/"><b>${r.name}</b><span>${esc(r.tagline)}</span></a>`).join("")}</div></aside>` : ""}
</main>`;
  return page({
    title: `${lib.name} — HolyPHP library`,
    description: `${lib.name}: ${lib.tagline} Overview, installation, documentation and examples.`,
    base: "../../",
    canonical: `libraries/${lib.name}/`,
    body,
    script: TABS_JS,
  });
}

function libraryCard(lib) {
  const hay = [lib.name, lib.tagline, lib.description, lib.cat, lib.source, ...lib.tags].join(" ").toLowerCase();
  const srcTag = lib.source === "bundled" ? "bundled" : (lib.source === "official" ? "official" : "community");
  return `<a class="lib-card" href="${lib.name}/" data-search="${esc(hay)}" data-cat="${esc(lib.cat)}" data-source="${lib.source}">
  <span class="lib-glyph" aria-hidden="true">${esc(lib.glyph)}</span>
  <span class="lib-card-body"><b>${esc(lib.name)}</b><span>${esc(lib.tagline)}</span>
  <small>${esc(lib.cat)} · v${esc(lib.version)} · <em class="src-tag ${lib.source}">${srcTag}</em></small></span>
</a>`;
}

function libraryIndex(libs) {
  const bundledCount = libs.filter((l) => l.source === "bundled").length;
  const officialCount = libs.filter((l) => l.source === "official").length;
  const communityCount = libs.filter((l) => l.source === "community").length;
  const catOrder = [
    "Web & networking",
    "Data formats",
    "Data structures",
    "Text & strings",
    "Security & encoding",
    "Tooling & CLI",
    "Application & logic",
    "Math, time & IDs",
    "Concurrency",
    "Desktop",
    "Community",
  ];
  const seenCats = [...new Set(libs.map((l) => l.cat))];
  const cats = [
    ...catOrder.filter((c) => seenCats.includes(c)),
    ...seenCats.filter((c) => !catOrder.includes(c)),
  ];
  const body = `<main class="site-page libs-hub">
<section class="libs-hero">
  <div class="section-kicker">Libraries</div>
  <h1>Add what your program needs.</h1>
  <p class="lead">${bundledCount} essential libraries ship bundled with the compiler, ${officialCount} official first-party libraries install from the registry with <code>hphp install &lt;name&gt;</code>, and community packages published via <code>hphp pkg publish</code> appear live below.</p>
  <label class="libs-search"><span class="sr-only">Search libraries</span>
    <input id="lib-q" type="search" placeholder="Search libraries — e.g. router, jwt, yaml, csv, graph, cron, uuid" autocomplete="off">
  </label>
  <div class="libs-sources" role="group" aria-label="Filter by source">
    <button class="src-chip active" data-source="">All <small id="cnt-all">${libs.length}</small></button>
    <button class="src-chip" data-source="bundled">Bundled <small id="cnt-bundled">${bundledCount}</small></button>
    <button class="src-chip" data-source="official">Official <small id="cnt-official">${officialCount}</small></button>
    <button class="src-chip" data-source="community">Community <small id="cnt-community">${communityCount}</small></button>
  </div>
  <div class="libs-chips" role="group" aria-label="Filter by category">
    <button class="chip active" data-cat="">All topics</button>${cats.map((c) => `<button class="chip" data-cat="${esc(c)}">${esc(c)}</button>`).join("")}
  </div>
</section>
<section class="libs-section" id="popular">
  <h2>Popular</h2>
  <div class="lib-grid">${libs.slice(0, POPULAR).map(libraryCard).join("\n")}</div>
</section>
<section class="libs-section" id="all">
  <h2>All libraries <span class="muted" id="lib-count">(${libs.length})</span></h2>
  <div class="lib-grid" id="lib-all">${libs.map(libraryCard).join("\n")}</div>
  <p class="libs-empty" id="lib-empty" hidden>No library matches. Try another word, or <a href="../pkg.html">search the package registry</a> with <code>hphp pkg search</code>.</p>
</section>
<section class="libs-section libs-note">
  <h2>Bundled vs. official vs. community</h2>
  <p><b>Bundled</b> libraries (${bundledCount}) ship inside the compiler binary so <code>import "&lt;name&gt;";</code> works offline. <b>Official</b> libraries (${officialCount}) are maintained with HolyPHP and hosted at <code>http://hphp.ch:8930</code> — <code>hphp install &lt;name&gt;</code> installs them without a community review prompt, and their names are reserved. <b>Community</b> packages are published by anyone using <code>hphp pkg publish</code>; they are always reviewed before installing and listed live from the registry.</p>
  <h2>Built into the language</h2>
  <p>Some features need no library at all: strings, arrays, math, JSON, regular expressions, files, dates, hashing and SQLite are built-in functions. See the <a href="../docs.html">documentation</a>.</p>
  <h2>Publish your own</h2>
  <p>Start with <code>hphp create mylib -t lib</code>, test it with <code>hphp test</code>, then <code>hphp pkg publish</code>. See <a href="../pkg.html">Projects &amp; packages</a>.</p>
</section>
</main>`;
  const script = `
<script>
(function () {
  var q = document.getElementById("lib-q"), cat = "", src = "";
  var grid = document.getElementById("lib-all");
  var popular = document.getElementById("popular"), count = document.getElementById("lib-count"), empty = document.getElementById("lib-empty");
  var cntAll = document.getElementById("cnt-all"), cntCommunity = document.getElementById("cnt-community");
  function getCards() { return grid.querySelectorAll(".lib-card"); }
  function apply() {
    var cards = getCards();
    var words = q.value.toLowerCase().split(/\\s+/).filter(Boolean), shown = 0;
    cards.forEach(function (c) {
      var ok = (!cat || c.getAttribute("data-cat") === cat) &&
               (!src || c.getAttribute("data-source") === src) &&
               words.every(function (w) { return c.getAttribute("data-search").indexOf(w) >= 0; });
      c.hidden = !ok; if (ok) shown++;
    });
    popular.hidden = words.length > 0 || cat !== "" || src !== "";
    count.textContent = "(" + shown + ")";
    empty.hidden = shown > 0;
  }
  function escHtml(s) {
    return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
  }
  q.addEventListener("input", apply);
  document.querySelectorAll(".chip").forEach(function (b) {
    b.addEventListener("click", function () {
      cat = b.getAttribute("data-cat");
      document.querySelectorAll(".chip").forEach(function (x) { x.classList.toggle("active", x === b); });
      apply();
    });
  });
  document.querySelectorAll(".src-chip").forEach(function (b) {
    b.addEventListener("click", function () {
      src = b.getAttribute("data-source");
      document.querySelectorAll(".src-chip").forEach(function (x) { x.classList.toggle("active", x === b); });
      apply();
    });
  });
  var params = new URLSearchParams(location.search);
  var initial = params.get("q");
  if (initial) { q.value = initial; }
  var initialSrc = params.get("source");
  if (initialSrc === "bundled" || initialSrc === "official" || initialSrc === "community") {
    src = initialSrc;
    document.querySelectorAll(".src-chip").forEach(function (x) { x.classList.toggle("active", x.getAttribute("data-source") === src); });
  }
  apply();
  fetch("/api/registry/packages.json").then(function (r) {
    if (!r.ok) return null;
    return r.json();
  }).then(function (items) {
    if (!Array.isArray(items)) return;
    var existing = {};
    getCards().forEach(function (c) {
      var b = c.querySelector("b");
      if (b) existing[b.textContent.trim()] = true;
    });
    var added = 0;
    items.forEach(function (p) {
      if (!p || p.tier !== "community" || !p.name || existing[p.name]) return;
      existing[p.name] = true;
      var desc = p.description || "Community package from the HolyPHP registry.";
      var ver = p.version || "1.0.0";
      var glyph = p.name.replace(/[^a-zA-Z0-9]/g, "").slice(0, 2).toUpperCase() || "PK";
      var hay = [p.name, desc, "community", p.author || ""].join(" ").toLowerCase();
      var a = document.createElement("a");
      a.className = "lib-card";
      a.href = "community/?pkg=" + encodeURIComponent(p.name);
      a.setAttribute("data-search", hay);
      a.setAttribute("data-cat", "Community");
      a.setAttribute("data-source", "community");
      a.innerHTML = '<span class="lib-glyph" aria-hidden="true">' + escHtml(glyph) + '</span>' +
        '<span class="lib-card-body"><b>' + escHtml(p.name) + '</b><span>' + escHtml(desc) + '</span>' +
        '<small>Community · v' + escHtml(ver) + ' · <em class="src-tag community">community</em></small></span>';
      grid.appendChild(a);
      added++;
    });
    if (added > 0) {
      var allTotal = getCards().length;
      var commTotal = grid.querySelectorAll('.lib-card[data-source="community"]').length;
      if (cntAll) cntAll.textContent = String(allTotal);
      if (cntCommunity) cntCommunity.textContent = String(commTotal);
      apply();
    }
  }).catch(function () {});
})();
</script>`;
  return page({
    title: "Libraries — HolyPHP",
    description: "HolyPHP bundled, official, and community registry libraries: HTTP, async, data formats (YAML, TOML, CSV, XML, Markdown), data structures, security (JWT, TOTP), CLI tools, testing, threads and desktop UI.",
    base: "../",
    canonical: "libraries/",
    body,
    script,
  });
}

function communityPackagePage() {
  const body = `<main class="site-page lib-page" data-tabs id="comm-root">
<nav class="crumbs"><a href="../?source=community">Libraries</a> <span>/</span> <span id="comm-crumb">Community package</span></nav>
<header class="lib-head">
  <span class="lib-glyph" id="comm-glyph" aria-hidden="true">PK</span>
  <div>
    <h1 id="comm-name">Loading…</h1>
    <p class="lib-tagline" id="comm-desc">Fetching package details from the HolyPHP registry.</p>
    <div class="lib-meta">
      <span id="comm-ver">v—</span>
      <span>Community</span>
      <span class="lib-badge lib-badge-community">community</span>
      <code id="comm-cmd">hphp install …</code>
    </div>
  </div>
</header>
<div class="tab-bar" role="tablist">
  <a href="#overview" role="tab" data-tab-button="overview">Overview</a>
  <a href="#installation" role="tab" data-tab-button="installation">Installation</a>
</div>
<section class="tab-panel" data-tab-panel="overview" role="tabpanel" aria-label="Overview">
  <h2 class="tab-title">Overview</h2>
  <p id="comm-overview-text">This package was published to the HolyPHP registry using <code>hphp pkg publish</code>.</p>
  <p>Community packages are written by third-party authors. When installing, <code>hphp</code> prints a capability review summary and asks for confirmation before adding the package.</p>
  <table>
    <tr><th>Package</th><td><code id="comm-tbl-name">—</code></td></tr>
    <tr><th>Version</th><td id="comm-tbl-ver">—</td></tr>
    <tr><th>Tier</th><td>community</td></tr>
    <tr><th>Author</th><td id="comm-tbl-author">—</td></tr>
    <tr><th>Entry file</th><td><code id="comm-tbl-entry">—</code></td></tr>
    <tr><th>Registry</th><td><code>http://hphp.ch:8930</code></td></tr>
  </table>
</section>
<section class="tab-panel" data-tab-panel="installation" role="tabpanel" aria-label="Installation">
  <h2 class="tab-title">Installation</h2>
  <h2>In a project</h2>
  <pre><code class="bash" id="comm-install-proj">hphp install &lt;name&gt;</code></pre>
  <h2>Outside a project</h2>
  <pre><code class="bash" id="comm-install-global">hphp pkg install &lt;name&gt;</code></pre>
  <h2>Use it</h2>
  <pre><code class="hphp" id="comm-import">import "&lt;name&gt;";</code></pre>
  <p>In non-interactive environments (CI), pass <code>--trust</code> (<code>hphp install --trust</code>). See <a href="../../pkg.html">Bundled, official and community packages</a>.</p>
</section>
</main>`;
  const script = TABS_JS + `
<script>
(function () {
  var pkg = new URLSearchParams(location.search).get("pkg") || "";
  function setText(id, val) { var el = document.getElementById(id); if (el) el.textContent = val; }
  if (!pkg) {
    setText("comm-name", "Community package");
    setText("comm-desc", "No package specified. Browse all community packages from the library hub.");
    return;
  }
  setText("comm-crumb", pkg);
  setText("comm-name", pkg);
  setText("comm-glyph", pkg.replace(/[^a-zA-Z0-9]/g, "").slice(0, 2).toUpperCase() || "PK");
  setText("comm-cmd", "hphp install " + pkg);
  setText("comm-install-proj", "hphp install " + pkg);
  setText("comm-install-global", "hphp pkg install " + pkg);
  setText("comm-import", 'import "' + pkg + '";');
  document.title = pkg + " — HolyPHP community package";
  fetch("/api/registry/packages.json").then(function (r) {
    if (!r.ok) throw new Error("http " + r.status);
    return r.json();
  }).then(function (items) {
    var hit = Array.isArray(items) && items.find(function (p) { return p && p.name === pkg && p.tier === "community"; });
    if (!hit) {
      setText("comm-desc", 'Community package "' + pkg + '" was not found in the registry.');
      return;
    }
    var desc = hit.description || "Community package from the HolyPHP registry.";
    var ver = hit.version || "1.0.0";
    var author = hit.author || "(not specified)";
    var entry = hit.entry || (hit.name + ".hphp");
    setText("comm-desc", desc);
    setText("comm-overview-text", desc);
    setText("comm-ver", "v" + ver);
    setText("comm-tbl-name", hit.name);
    setText("comm-tbl-ver", ver);
    setText("comm-tbl-author", author);
    setText("comm-tbl-entry", entry);
  }).catch(function () {
    setText("comm-desc", "Could not reach the registry API. Try again later or run: hphp pkg search " + pkg);
  });
})();
</script>`;
  return page({
    title: "Community package — HolyPHP",
    description: "Details and install instructions for a community package published to the HolyPHP registry.",
    base: "../../",
    canonical: "libraries/community/",
    body,
    script,
  });
}

function redirectPage(to, title) {
  return `<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<title>${esc(title)} — moved</title>
<link rel="canonical" href="https://hphp.ch/${to.replace(/^\/+/, "")}">
<meta http-equiv="refresh" content="0; url=${to}">
<script>location.replace(${JSON.stringify(to)} + (${JSON.stringify(to)}.indexOf("#") < 0 ? location.hash : ""));</script>
</head><body><p>This page moved to <a href="${to}">${to}</a>.</p></body></html>
`;
}

/* ---------------- documentation ---------------- */

function sectionsOf(html, level = "h2") {
  const main = mainOf(html);
  const re = new RegExp(`(?=<${level}[\\s>])`);
  const parts = main.split(re);
  const intro = parts[0];
  const out = [];
  for (const p of parts.slice(1)) {
    const m = p.match(new RegExp(`<${level}[^>]*>([\\s\\S]*?)<\\/${level}>`));
    if (!m) continue;
    out.push({ title: m[1].replace(/<[^>]+>/g, "").trim(), html: p.trim() });
  }
  return { intro, sections: out };
}

function documentationPage() {
  const groups = [];

  /* Language: one tab per section of lang.html */
  const lang = sectionsOf(read(path.join(DOCS, "lang.html")));
  groups.push({
    title: "Language",
    tabs: lang.sections.map((s) => ({ id: slug(s.title), title: s.title.replace(/&amp;/g, "&"), html: s.html })),
  });

  /* Standard library: one tab per builtin category of builtins.html */
  const bi = read(path.join(DOCS, "builtins.html"));
  const biMain = mainOf(bi);
  const biParts = biMain.split(/(?=<h2 class="bi-group")/).slice(1);
  const stdTabs = [];
  for (const p of biParts) {
    const m = p.match(/<h2 class="bi-group" id="cat-([^"]+)">([^<]*)<span class="muted small">\((\d+)\)<\/span><\/h2>/);
    if (!m) continue;
    const title = m[2].trim().replace(/&amp;/g, "&");
    let html = p.replace(/<h2 class="bi-group"[^>]*>[\s\S]*?<\/h2>/, `<h2>${esc(title)} <span class="muted small">(${m[3]} functions)</span></h2>`);
    html = html.replace(/(<\/div>\s*)+$/, (s) => s);   /* keep rows intact */
    stdTabs.push({ id: "std-" + m[1].replace(/-+$/, ""), title, html, count: +m[3] });
  }
  /* SQLite is built in too */
  const sqliteSrc = path.join(SRC, "_sqlite.html");
  if (fs.existsSync(sqliteSrc)) stdTabs.push({ id: "sqlite", title: "SQLite", html: read(sqliteSrc) });
  const order = ["Strings", "Math", "Arrays", "Regex", "Time", "Hash & encode", "Types & vars", "System & I/O", "HTTP & MySQL", "SQLite", "Predefined constants", "UI (desktop)", "Unsafe / FFI", "Other"];
  stdTabs.sort((a, b) => (order.indexOf(a.title) + 99) % 99 - (order.indexOf(b.title) + 99) % 99);
  groups.push({ title: "Standard library", tabs: stdTabs });

  /* Tooling */
  groups.push({
    title: "Tooling",
    tabs: [
      { id: "command-line", title: "Command line", html: mainOf(read(path.join(DOCS, "cli.html"))).replace(/<h1[\s\S]*?<\/h1>/, "<h2>Command line</h2>") },
      { id: "projects", title: "Projects & packages", html: mainOf(read(path.join(DOCS, "pkg.html"))).replace(/<h1[\s\S]*?<\/h1>/, "<h2>Projects &amp; packages</h2>") },
      ...Object.values(NOT_LIBRARIES).map((t) => ({
        id: t.href.split("#")[1], title: t.title, html: read(path.join(SRC, t.src)),
      })),
      { id: "libraries", title: "Libraries ↗", href: "libraries/" },
    ],
  });

  const allTabs = groups.flatMap((g) => g.tabs).filter((t) => !t.href);
  const side = groups.map((g) => `<div class="doc-group"><h3>${esc(g.title)}</h3>${g.tabs.map((t) => t.href
      ? `<a class="doc-link" href="${t.href}">${esc(t.title)}</a>`
      : `<a class="doc-link" href="#${t.id}" data-tab-button="${t.id}">${esc(t.title)}${t.count ? ` <small>${t.count}</small>` : ""}</a>`).join("")}</div>`).join("\n");

  const body = `<main class="site-page doc-page" data-tabs>
<aside class="doc-side" aria-label="Documentation topics">
  <label class="doc-search"><span class="sr-only">Search functions</span><input id="doc-q" type="search" placeholder="Search functions…" autocomplete="off"></label>
  ${side}
</aside>
<div class="doc-body">
  <button class="doc-menu" type="button" aria-label="Topics" onclick="document.querySelector('.doc-side').classList.toggle('open')">☰ Topics</button>
  <section class="tab-panel" data-tab-panel="search-results" hidden><h2>Search results</h2><div id="doc-results"></div></section>
${allTabs.map((t) => `  <section class="tab-panel" data-tab-panel="${t.id}">
${t.html}
  </section>`).join("\n")}
</div>
</main>`;

  const script = TABS_JS + `
<script>
(function () {
  var q = document.getElementById("doc-q"), out = document.getElementById("doc-results");
  var rows = Array.prototype.slice.call(document.querySelectorAll(".doc-body .bi-row[data-name]"));
  var last = "";
  q.addEventListener("input", function () {
    var w = q.value.trim().toLowerCase();
    if (!w) { if (last) window.__showTab(last, true); last = ""; return; }
    if (!last) last = (location.hash.slice(1) || "variables-and-types");
    var hits = rows.filter(function (r) { return r.getAttribute("data-name").indexOf(w) >= 0 || r.textContent.toLowerCase().indexOf(w) >= 0; }).slice(0, 80);
    out.innerHTML = hits.length ? "" : "<p class='muted'>No function matches “" + w.replace(/</g, "&lt;") + "”.</p>";
    hits.forEach(function (r) { out.appendChild(r.cloneNode(true)); });
    document.querySelectorAll("[data-tab-panel]").forEach(function (p) { p.hidden = p.getAttribute("data-tab-panel") !== "search-results"; });
  });
})();
</script>`;
  return page({
    title: "Documentation — HolyPHP",
    description: "HolyPHP documentation: the language (types, functions, classes, closures, memory model), the standard library by topic (strings, math, arrays, regex, time, files, SQLite) and the toolchain.",
    base: "",
    canonical: "docs.html",
    body,
    script,
  });
}

/* ---------------- main ---------------- */

const libs = loadLibraries();
write(path.join(DOCS, "lib-ui.html"), redirectPage("libraries/holyui/", "HolyUI"));
write(path.join(DOCS, "libraries", "ui", "index.html"), redirectPage("/libraries/holyui/", "HolyUI"));
write(path.join(DOCS, "libraries", "index.html"), libraryIndex(libs));
write(path.join(DOCS, "libraries", "community", "index.html"), communityPackagePage());
for (const lib of libs) write(path.join(DOCS, "libraries", lib.name, "index.html"), libraryPage(lib, libs));
for (const lib of libs) {
  if (!LEGACY_REDIRECTS.has(lib.name)) continue;
  const old = path.join(DOCS, `lib-${lib.name}.html`);
  if (fs.existsSync(old) && !/http-equiv="refresh"/.test(read(old))) {
    /* the content lives in docs/libraries/src now; keep the old URL working */
    write(old, redirectPage(`libraries/${lib.name}/`, lib.name));
  } else if (!fs.existsSync(old)) {
    write(old, redirectPage(`libraries/${lib.name}/`, lib.name));
  }
}
/* tools that are not libraries: old library URLs point to their docs tab */
for (const [name, t] of Object.entries(NOT_LIBRARIES)) {
  write(path.join(DOCS, `lib-${name}.html`), redirectPage(t.href, t.title));
  const libPage = path.join(DOCS, "libraries", name, "index.html");
  write(libPage, redirectPage(`/${t.href}`, t.title));
}
const sqliteOld = path.join(DOCS, "lib-sqlite.html");
if (fs.existsSync(sqliteOld) && !/http-equiv="refresh"/.test(read(sqliteOld))) {
  const sec = mainOf(read(sqliteOld)).replace(/<h1>[\s\S]*?<\/h1>/, "<h2>SQLite</h2>");
  write(path.join(SRC, "_sqlite.html"), `<!-- built-in SQLite: the SQLite tab of docs.html (scripts/gensite.js) -->\n${sec.trim()}\n`);
  write(sqliteOld, redirectPage("docs.html#sqlite", "sqlite"));
}
write(path.join(DOCS, "docs.html"), documentationPage());

/* sitemap: the library URLs are generated, everything else stays as written */
const smPath = path.join(DOCS, "sitemap.xml");
if (fs.existsSync(smPath)) {
  let sm = read(smPath).split("\n")
    .filter((l) => !/hphp\.ch\/(lib-[a-z]+\.html|libraries\/)/.test(l)).join("\n");
  const urls = ["libraries/", ...libs.map((l) => `libraries/${l.name}/`)]
    .map((u) => `  <url><loc>https://hphp.ch/${u}</loc></url>`).join("\n");
  sm = sm.replace("</urlset>", `${urls}\n</urlset>`);
  write(smPath, sm);
}
console.log(`gensite ok: ${libs.length} libraries, docs.html, redirects`);
