#!/usr/bin/env node
/* scripts/lib-coverage.js — exact statement/line coverage runner for bundled
 * HolyPHP libraries (packages/lib/<name>/<name>.hphp) tested by
 * tests/positive/lib_<name>.hphp.
 *
 * Usage:
 *   node scripts/lib-coverage.js                 # run all 50 new official libs
 *   node scripts/lib-coverage.js ansi jwt yaml   # run specific lib(s)
 *   node scripts/lib-coverage.js --verbose jwt   # show uncovered line contents
 */
"use strict";
const fs = require("fs");
const path = require("path");
const { execFile } = require("child_process");
const os = require("os");

const ROOT = path.join(__dirname, "..");
const HPHP = process.platform === "win32" ? path.join(ROOT, "hphp.exe") : path.join(ROOT, "hphp");
const LIB_DIR = path.join(ROOT, "packages", "lib");
const TEST_DIR = path.join(ROOT, "tests", "positive");
const TMP_ROOT = path.join(ROOT, "scratch", "cov_tmp");

const ORIGINAL_OFFICIAL = new Set(["async", "cli", "dotenv", "html", "http", "ide", "testing", "thread", "holyui", "websocket"]);

/* Tokenize HolyPHP source preserving exact character offsets & 1-based lines */
function tokenize(src) {
  const toks = [];
  let i = 0, line = 1, n = src.length;
  while (i < n) {
    const c = src[i];
    if (c === "\n") { line++; i++; continue; }
    if (c === " " || c === "\t" || c === "\r") { i++; continue; }
    // Line comment
    if (c === "/" && src[i + 1] === "/") {
      const start = i;
      while (i < n && src[i] !== "\n") i++;
      continue;
    }
    if (c === "#") {
      while (i < n && src[i] !== "\n") i++;
      continue;
    }
    // Block comment
    if (c === "/" && src[i + 1] === "*") {
      i += 2;
      while (i < n && !(src[i] === "*" && src[i + 1] === "/")) {
        if (src[i] === "\n") line++;
        i++;
      }
      i += 2;
      continue;
    }
    // String literal
    if (c === '"' || c === "'") {
      const start = i, sline = line, q = c;
      i++;
      while (i < n && src[i] !== q) {
        if (src[i] === "\\") {
          if (src[i + 1] === "\n") line++;
          i += 2;
          continue;
        }
        if (src[i] === "\n") line++;
        i++;
      }
      if (i < n) i++;
      toks.push({ type: "str", val: src.slice(start, i), start, end: i, line: sline });
      continue;
    }
    // <?php tag
    if (c === "<" && src.slice(i, i + 5) === "<?php") {
      toks.push({ type: "tag", val: "<?php", start: i, end: i + 5, line });
      i += 5;
      continue;
    }
    // Variable
    if (c === "$") {
      const start = i;
      i++;
      while (i < n && /[A-Za-z0-9_]/.test(src[i])) i++;
      toks.push({ type: "var", val: src.slice(start, i), start, end: i, line });
      continue;
    }
    // Identifier / keyword
    if (/[A-Za-z_]/.test(c)) {
      const start = i;
      i++;
      while (i < n && /[A-Za-z0-9_]/.test(src[i])) i++;
      toks.push({ type: "id", val: src.slice(start, i), start, end: i, line });
      continue;
    }
    // Number
    if (/[0-9]/.test(c)) {
      const start = i;
      while (i < n && /[0-9a-fA-FxX._]/.test(src[i])) i++;
      toks.push({ type: "num", val: src.slice(start, i), start, end: i, line });
      continue;
    }
    // Punctuation / operators
    if ("{}()[];,:?".includes(c)) {
      toks.push({ type: "punc", val: c, start: i, end: i + 1, line });
      i++;
      continue;
    }
    // Multi-char operators (->, =>, ==, ===, !=, !==, <=, >=, &&, ||, ++, --, .=, +=, etc.)
    const two = src.slice(i, i + 2);
    const three = src.slice(i, i + 3);
    if (three === "===" || three === "!==" || three === "<=>" || three === "??=") {
      toks.push({ type: "op", val: three, start: i, end: i + 3, line });
      i += 3;
      continue;
    }
    if (["->", "=>", "::", "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", ".=", "%=", "??", "<<", ">>"].includes(two)) {
      toks.push({ type: "op", val: two, start: i, end: i + 2, line });
      i += 2;
      continue;
    }
    toks.push({ type: "op", val: c, start: i, end: i + 1, line });
    i++;
  }
  return toks;
}

/* Instrument every statement inside function/method blocks with __cov_hit(LINE);
 * Returns { code, lines: Set<number> } */
function instrument(rawSrc) {
  const src = rawSrc.replace(/\r\n/g, "\n");
  const toks = tokenize(src);
  const insertions = []; // { pos, text }
  const coveredTargets = new Set();

  // Stack of brace contexts: "class" | "fn" | "stmt" | "other"
  const braceStack = [];
  let parenDepth = 0;
  let bracketDepth = 0;
  let expectingStmt = false; // true at start of a statement inside fn/stmt block

  function inCodeBlock() {
    if (!braceStack.length) return false;
    const top = braceStack[braceStack.length - 1];
    return top === "fn" || top === "stmt";
  }

  // Classify what kind of `{` is at token index idx
  function classifyOpenBrace(idx) {
    // Walk backwards skipping parens/types/visibility to see what introduced `{`
    let j = idx - 1;
    // Skip return type annotations like `: int`, `: ?string`, `: array`
    while (j >= 0) {
      const t = toks[j];
      if (t.type === "punc" && t.val === ")") {
        // Jump to matching `(`
        let d = 1;
        j--;
        while (j >= 0 && d > 0) {
          if (toks[j].type === "punc" && toks[j].val === ")") d++;
          else if (toks[j].type === "punc" && toks[j].val === "(") d--;
          j--;
        }
        // Now toks[j] is the keyword or name before `(`
        if (j >= 0 && toks[j].type === "id") {
          const kw = toks[j].val;
          if (kw === "if" || kw === "elseif" || kw === "while" || kw === "for" || kw === "foreach" || kw === "catch") {
            return "stmt";
          }
          if (kw === "use") {
            // closure `function(...) use (...) {` -> keep walking back to `function`
            j--;
            continue;
          }
          if (kw === "function") return "fn";
          // Named function/method: `function foo(...)`
          if (j >= 1 && toks[j - 1].type === "id" && toks[j - 1].val === "function") return "fn";
        }
        break;
      }
      if (t.type === "id" && (t.val === "else" || t.val === "try" || t.val === "finally" || t.val === "do")) {
        return "stmt";
      }
      if (t.type === "id" && (t.val === "class" || t.val === "interface" || t.val === "trait")) {
        return "class";
      }
      // Inside a class header: `class Foo extends Bar implements Baz {`
      if (t.type === "id" || t.type === "punc" && (t.val === ":" || t.val === "?" || t.val === ",")) {
        // Check if `class` is earlier in this header (before `;` or `{` or `}`)
        let k = j;
        while (k >= 0 && !(toks[k].type === "punc" && (toks[k].val === ";" || toks[k].val === "{" || toks[k].val === "}"))) {
          if (toks[k].type === "id" && toks[k].val === "class") return "class";
          k--;
        }
        j--;
        continue;
      }
      break;
    }
    return inCodeBlock() ? "stmt" : "other";
  }

  for (let i = 0; i < toks.length; i++) {
    const t = toks[i];

    // If we are at the start of a statement inside a code block:
    if (expectingStmt && parenDepth === 0 && bracketDepth === 0 && inCodeBlock()) {
      // Closing brace ends the block — no statement here
      if (t.type === "punc" && t.val === "}") {
        expectingStmt = false;
      } else if (t.type === "id" && (t.val === "else" || t.val === "elseif" || t.val === "catch" || t.val === "finally")) {
        // Continuation of previous if/try block, not a new standalone statement
        expectingStmt = false;
      } else if (t.type === "id" && t.val === "global") {
        // Keep `global $x;` untouched as declaration; don't insert probe before `global`
        expectingStmt = false;
      } else if (t.type === "punc" && t.val === ";") {
        // Empty statement
        expectingStmt = true;
        continue;
      } else {
        insertions.push({ pos: t.start, text: `__cov_hit(${t.line}); ` });
        coveredTargets.add(t.line);
        expectingStmt = false;
      }
    }

    if (t.type === "punc") {
      if (t.val === "(") parenDepth++;
      else if (t.val === ")") parenDepth = Math.max(0, parenDepth - 1);
      else if (t.val === "[") bracketDepth++;
      else if (t.val === "]") bracketDepth = Math.max(0, bracketDepth - 1);
      else if (t.val === "{") {
        const kind = classifyOpenBrace(i);
        braceStack.push(kind);
        if (kind === "fn" || kind === "stmt") {
          expectingStmt = true;
        } else {
          expectingStmt = false;
        }
      } else if (t.val === "}") {
        const popped = braceStack.pop();
        if (inCodeBlock() && parenDepth === 0 && bracketDepth === 0) {
          // If this `}` closed a nested statement block (if/for/while/try/etc.),
          // the next token might be a new statement (or else/elseif/catch/finally)
          if (popped === "stmt") {
            expectingStmt = true;
          }
        } else {
          expectingStmt = false;
        }
      } else if (t.val === ";") {
        if (inCodeBlock() && parenDepth === 0 && bracketDepth === 0) {
          expectingStmt = true;
        }
      }
    }
  }

  // Apply insertions in reverse offset order
  insertions.sort((a, b) => b.pos - a.pos);
  let out = src;
  for (const ins of insertions) {
    out = out.slice(0, ins.pos) + ins.text + out.slice(ins.pos);
  }

  const preamble = `$__COV_HITS = [];
function __cov_hit(int $line): void {
    global $__COV_HITS;
    $__COV_HITS[$line] = 1;
}
function __cov_dump(string $path): void {
    global $__COV_HITS;
    $keys = array_keys($__COV_HITS);
    file_put_contents($path, json_encode($keys));
}
`;
  if (out.startsWith("<?php")) {
    out = out.replace(/^<\?php\s*\n?/, `<?php\n${preamble}\n`);
  } else {
    out = `${preamble}\n${out}`;
  }

  return { code: out, lines: [...coveredTargets].sort((a, b) => a - b) };
}

function runOne(name, verbose) {
  return new Promise((resolve) => {
    const libPath = path.join(LIB_DIR, name, `${name}.hphp`);
    const testPath = path.join(TEST_DIR, `lib_${name}.hphp`);
    if (!fs.existsSync(libPath)) return resolve({ name, ok: false, err: `missing ${libPath}` });
    if (!fs.existsSync(testPath)) return resolve({ name, ok: false, err: `missing ${testPath}` });

    const workDir = path.join(TMP_ROOT, name);
    fs.mkdirSync(workDir, { recursive: true });

    const rawLib = fs.readFileSync(libPath, "utf8");
    const libLines = rawLib.replace(/\r\n/g, "\n").split("\n");
    const { code: instCode, lines: targetLines } = instrument(rawLib);

    const instLibPath = path.join(workDir, `${name}_cov.hphp`);
    const covJsonPath = path.join(workDir, "cov.json");
    const testCopyPath = path.join(workDir, `test_${name}.hphp`);

    fs.writeFileSync(instLibPath, instCode);
    if (fs.existsSync(covJsonPath)) fs.unlinkSync(covJsonPath);

    let testSrc = fs.readFileSync(testPath, "utf8").replace(/\r\n/g, "\n");
    const importRe = new RegExp(`import\\s+["']${name}["']\\s*;`);
    if (!importRe.test(testSrc)) {
      return resolve({ name, ok: false, err: `test file does not contain import "${name}";` });
    }
    testSrc = testSrc.replace(importRe, `import "./${name}_cov.hphp";`);
    const escapedCovPath = covJsonPath.replace(/\\/g, "/");
    testSrc += `\n__cov_dump("${escapedCovPath}");\n`;
    fs.writeFileSync(testCopyPath, testSrc);

    execFile(HPHP, ["run", testCopyPath], { cwd: workDir, timeout: 60000, maxBuffer: 4 * 1024 * 1024 }, (err, stdout, stderr) => {
      if (err) {
        return resolve({
          name,
          ok: false,
          err: (stderr || stdout || err.message).trim().split("\n").slice(0, 8).join("\n"),
        });
      }
      if (!fs.existsSync(covJsonPath)) {
        return resolve({ name, ok: false, err: "cov.json not produced (test exited early?)" });
      }
      const hits = new Set(JSON.parse(fs.readFileSync(covJsonPath, "utf8")).map(Number));
      const total = targetLines.length;
      const hitCount = targetLines.filter((l) => hits.has(l)).length;
      const missed = targetLines.filter((l) => !hits.has(l));
      const pct = total ? (hitCount / total) * 100 : 100;
      const missedDetails = verbose ? missed.map((l) => `    L${l}: ${libLines[l - 1]}`) : [];
      resolve({ name, ok: true, hitCount, total, pct, missed, missedDetails });
    });
  });
}

async function main() {
  const args = process.argv.slice(2);
  let verbose = false;
  let requested = [];
  for (const a of args) {
    if (a === "--verbose" || a === "-v") verbose = true;
    else requested.push(a);
  }

  let names = requested;
  if (!names.length) {
    names = fs.readdirSync(LIB_DIR)
      .filter((d) => !ORIGINAL_OFFICIAL.has(d) && fs.existsSync(path.join(LIB_DIR, d, `${d}.hphp`)))
      .sort();
  }

  fs.mkdirSync(TMP_ROOT, { recursive: true });

  const CONCURRENCY = Math.min(6, Math.max(2, os.cpus().length - 1));
  const results = new Array(names.length);
  let next = 0;

  async function worker() {
    while (next < names.length) {
      const idx = next++;
      results[idx] = await runOne(names[idx], verbose);
    }
  }
  await Promise.all(Array.from({ length: Math.min(CONCURRENCY, names.length) }, worker));

  let below98 = 0, failed = 0, sumHit = 0, sumTot = 0;
  for (const r of results) {
    if (!r.ok) {
      failed++;
      console.log(`FAIL  ${r.name.padEnd(14)} ${r.err}`);
    } else {
      sumHit += r.hitCount;
      sumTot += r.total;
      const flag = r.pct >= 98.0 ? "OK  " : "LOW ";
      if (r.pct < 98.0) below98++;
      const missStr = r.missed.length ? `  missed: ${r.missed.slice(0, 15).join(",")}${r.missed.length > 15 ? ` (+${r.missed.length - 15})` : ""}` : "";
      console.log(`${flag}  ${r.name.padEnd(14)} ${r.pct.toFixed(2).padStart(6)}%  (${String(r.hitCount).padStart(3)}/${String(r.total).padStart(3)})${missStr}`);
      if (verbose && r.missedDetails.length) {
        for (const d of r.missedDetails) console.log(d);
      }
    }
  }
  const overall = sumTot ? (sumHit / sumTot) * 100 : 0;
  console.log(`\nSummary: ${results.length} libs | overall ${overall.toFixed(2)}% (${sumHit}/${sumTot}) | failed=${failed} | below98=${below98}`);
  if (failed > 0 || below98 > 0) process.exit(1);
}

main();
