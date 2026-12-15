/* extension.js — HolyPHP 2.1+ Language Support for VS Code.
 *
 * Smart Native-First LSP Architecture:
 *   1. Auto-detects the `hphp` binary (`holyphp.compilerPath` -> custom
 *      `holyphp.hphpPath` -> workspace `./hphp` -> `PATH` `hphp`).
 *   2. Probes whether the binary supports native `hphp lsp` (HolyPHP 2.1+).
 *   3. When available, connects VS Code's LanguageClient directly to `hphp lsp`
 *      for real compiler diagnostics (type + borrow checker), doc-comment hover,
 *      type-aware completion, signature help, go-to-definition, formatting, and
 *      inlay hints.
 *   4. Falls back cleanly to the zero-dependency Node.js `server.bundle.js` +
 *      `Checker` (`hphp check`) on older installations or when `holyphp.lspMode`
 *      is `"fallback"`.
 */
"use strict";

const vscode = require("vscode");
const path = require("path");
const fs = require("fs");
const os = require("os");
const { execFile, spawnSync } = require("child_process");
const { LanguageClient, TransportKind } = require("vscode-languageclient/node");

const data = require("./lib/data");
const { collectSymbols } = require("./lib/symbols");
const { parseCompilerOutput, rangeFor, samePath } = require("./lib/diagnostics");
const { stripNonCode } = require("./lib/text");
const { formatIndentation } = require("./lib/format");
const {
  HOLYPHP_THEME_ID,
  MATERIAL_EXT_ID,
  findMaterialIconThemeExtension,
  syncMaterialIconTheme,
} = require("./lib/icon-theme");
const { detectShellKind, buildRunCommand, findHolyPhpProject } = require("./lib/runner");

let activeClient = null;
let activeOutputChannel = null;
const nativeLspCache = new Map();

function cfg() {
  return vscode.workspace.getConfiguration("holyphp");
}

function getWorkspaceRoot() {
  const folders = vscode.workspace.workspaceFolders;
  if (folders && folders.length > 0 && folders[0].uri && folders[0].uri.fsPath) {
    return folders[0].uri.fsPath;
  }
  return "";
}

function isExecutableFile(p) {
  try {
    if (!p || !fs.existsSync(p)) return false;
    const st = fs.statSync(p);
    return st.isFile();
  } catch (_) {
    return false;
  }
}

/* Auto-detect the hphp binary:
 *   1. `holyphp.compilerPath` (explicit override)
 *   2. `holyphp.hphpPath` (if user set a custom path other than default "hphp")
 *   3. Workspace `./hphp` (or `./hphp.exe` on Windows)
 *   4. `holyphp.hphpPath` ("hphp" on PATH) */
function resolveCompilerPath() {
  const c = cfg();
  const explicit = String(c.get("compilerPath", "") || "").trim();
  if (explicit) return explicit;

  const legacy = String(c.get("hphpPath", "hphp") || "").trim();
  if (legacy && legacy !== "hphp" && legacy !== "hphp.exe") {
    return legacy;
  }

  const root = getWorkspaceRoot();
  if (root) {
    const names = process.platform === "win32" ? ["hphp.exe", "hphp"] : ["hphp"];
    for (const name of names) {
      const candidate = path.join(root, name);
      if (isExecutableFile(candidate)) return candidate;
    }
  }

  return legacy || "hphp";
}

/* Probe whether `compilerPath` supports native `hphp lsp` (cached per path).
 * Uses `hphp help lsp` (stdout) and falls back to an actual LSP `initialize`
 * handshake so it works identically on Linux pipes, Node socketpairs, macOS,
 * and Windows. */
function supportsNativeLsp(compilerPath) {
  if (!compilerPath) return false;
  if (nativeLspCache.has(compilerPath)) return nativeLspCache.get(compilerPath);
  let supported = false;
  try {
    const help = spawnSync(compilerPath, ["help", "lsp"], {
      timeout: 2500,
      windowsHide: true,
      encoding: "utf8",
      stdio: ["ignore", "pipe", "pipe"],
    });
    const combined = String((help && help.stdout) || "") + "\n" + String((help && help.stderr) || "");
    if (help && help.status === 0 && /\bhphp\s+lsp\b/i.test(combined)) {
      supported = true;
    } else {
      const initBody = JSON.stringify({ jsonrpc: "2.0", id: 1, method: "initialize", params: { processId: process.pid, rootUri: null, capabilities: {} } });
      const exitBody = JSON.stringify({ jsonrpc: "2.0", method: "exit", params: {} });
      const input = `Content-Length: ${Buffer.byteLength(initBody)}\r\n\r\n${initBody}Content-Length: ${Buffer.byteLength(exitBody)}\r\n\r\n${exitBody}`;
      const probe = spawnSync(compilerPath, ["lsp"], {
        input,
        timeout: 2500,
        windowsHide: true,
        encoding: "utf8",
        stdio: ["pipe", "pipe", "pipe"],
      });
      supported = !!(probe && typeof probe.stdout === "string" && /"capabilities"\s*:/.test(probe.stdout));
    }
  } catch (_) {
    supported = false;
  }
  nativeLspCache.set(compilerPath, supported);
  return supported;
}

function runCompilerAsync(args, cwd, timeoutMs = 30000) {
  const hphp = resolveCompilerPath();
  return new Promise((resolve) => {
    execFile(
      hphp,
      args,
      { cwd: cwd || getWorkspaceRoot() || process.cwd(), windowsHide: true, timeout: timeoutMs, maxBuffer: 16 * 1024 * 1024 },
      (err, stdout, stderr) => {
        resolve({
          ok: !err,
          code: err ? (err.code || 1) : 0,
          err,
          stdout: String(stdout || ""),
          stderr: String(stderr || ""),
          compiler: hphp,
        });
      }
    );
  });
}

function createLogger() {
  if (typeof vscode.window.createOutputChannel === "function") {
    activeOutputChannel = vscode.window.createOutputChannel("HolyPHP");
    return {
      channel: activeOutputChannel,
      log(msg) {
        activeOutputChannel.appendLine(`[${new Date().toISOString()}] ${msg}`);
      },
      show() {
        activeOutputChannel.show(true);
      },
    };
  }
  return {
    channel: null,
    log(msg) { console.log("holyphp: " + msg); },
    show() {},
  };
}

/* ---------------- builtin reference command ---------------- */

function registerBuiltinReference(ctx) {
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.builtins", async () => {
      const all = data.load().builtins;
      const pick = await vscode.window.showQuickPick(all.map((b) => ({
        label: b.name,
        description: b.sig,
        detail: b.desc,
        builtin: b,
      })), { placeHolder: "Search 550+ HolyPHP builtins by name or description", matchOnDescription: true, matchOnDetail: true });
      if (!pick) return;
      const b = pick.builtin;
      const params = (b.params || []).map((p) => `- \`${p.name}\` (**${p.type}**): ${p.description || "—"}`).join("\n");
      let md = `# \`${b.name}()\`\n\n\`\`\`holyphp\n${b.sig}\n\`\`\`\n\n${b.desc || ""}`;
      if (params) md += `\n\n## Parameters\n\n${params}`;
      if (b.returns) md += `\n\n## Return value\n\n${b.returns}`;
      if (b.example) md += `\n\n## Example\n\n\`\`\`holyphp\n${b.example}\n\`\`\``;
      if (b.exampleOutput) md += `\n\nOutput:\n\n\`\`\`text\n${b.exampleOutput}\n\`\`\``;
      if (b.seeAlso && b.seeAlso.length) md += `\n\nSee also: ${b.seeAlso.map((n) => `\`${n}()\``).join(", ")}`;
      if (b.authoredNoCode) md += "\n\n> This builtin is interactive, blocking, unsafe, or has external side effects, so its reference intentionally omits a runnable sample.";
      if (b.unsafe) md += "\n\n> Requires an `unsafe { ... }` block.";
      const document = await vscode.workspace.openTextDocument({ language: "markdown", content: md });
      await vscode.window.showTextDocument(document, { preview: true });
    })
  );
}

/* ---------------- workspace index for fallback LSP ---------------- */

let workspaceIndexPromise = null;
function positionAt(text, offset, starts) {
  let lo = 0, hi = starts.length - 1;
  while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (starts[mid] <= offset) lo = mid; else hi = mid - 1; }
  return { line: lo, character: offset - starts[lo] };
}
function lineStartsFor(text) {
  const starts = [0];
  for (let i = 0; i < text.length; i++) if (text.charCodeAt(i) === 10) starts.push(i + 1);
  return starts;
}
function buildWorkspaceIndex() {
  if (workspaceIndexPromise) return workspaceIndexPromise;
  workspaceIndexPromise = (async () => {
    const limit = Math.max(100, Math.min(20000, cfg().get("maxIndexedFiles", 5000)));
    const files = await vscode.workspace.findFiles("**/*.hphp", "**/{node_modules,.git,build,dist,target}/**", limit);
    const entries = [];
    let cursor = 0;
    const workers = Array.from({ length: Math.min(12, files.length) }, async () => {
      while (cursor < files.length) {
        const uri = files[cursor++];
        try {
          const text = new TextDecoder("utf-8").decode(await vscode.workspace.fs.readFile(uri));
          const lineStarts = lineStartsFor(text);
          const symbols = collectSymbols(text);
          const add = (s, kind, owner) => entries.push({
            name: s.name, detail: s.detail || "", kind, owner,
            uri: uri.toString(), offset: s.nameOffset,
            range: (() => { const start = positionAt(text, s.nameOffset, lineStarts); return { start, end: { line: start.line, character: start.character + s.name.length } }; })(),
          });
          for (const c of symbols.classes) {
            add(c, c.kind === "enum" ? 10 : 5, "");
            for (const m of c.methods) add({ ...m, detail: `${c.name}::${m.name}(${m.paramsRaw || ""}): ${m.ret}` }, 6, c.name);
            for (const f of c.fields) add({ ...f, detail: `${c.name}.$${f.name}: ${f.type}` }, 8, c.name);
            for (const k of c.constants) add({ ...k, detail: `${c.name}::${k.name}` }, 14, c.name);
          }
          for (const f of symbols.functions) add({ ...f, detail: `(${f.paramsRaw || ""}): ${f.ret}` }, 12, "");
          for (const c of symbols.constants) add({ ...c, detail: "constant" }, 14, "");
          entries.push({ uri: uri.toString(), text });
        } catch (_) { /* unreadable or removed file */ }
      }
    });
    await Promise.all(workers);
    return entries;
  })().catch((err) => { workspaceIndexPromise = null; throw err; });
  return workspaceIndexPromise;
}

function registerIndexInvalidation(ctx) {
  const watcher = vscode.workspace.createFileSystemWatcher("**/*.hphp");
  const invalidate = () => { workspaceIndexPromise = null; };
  ctx.subscriptions.push(watcher, watcher.onDidChange(invalidate), watcher.onDidCreate(invalidate), watcher.onDidDelete(invalidate));
}

function registerServerWorkspaceRequests(client) {
  if (typeof client.onRequest !== "function") return;
  client.onRequest("holyphp/findDefinition", async ({ name, owner }) => {
    const entries = await buildWorkspaceIndex();
    const open = new Set(vscode.workspace.textDocuments.map((d) => d.uri.toString()));
    const result = entries.filter((x) => x.name === name && x.range && !open.has(x.uri) && (!owner || x.owner === owner || x.kind === 5 || x.kind === 10));
    return result.slice(0, 20).map((x) => ({ uri: x.uri, range: x.range }));
  });
  client.onRequest("holyphp/findWorkspaceSymbols", async ({ query, excludeUris }) => {
    const entries = await buildWorkspaceIndex(), excluded = new Set(excludeUris || []), q = String(query || "").toLowerCase();
    return entries.filter((x) => x.range && !excluded.has(x.uri) && (!q || x.name.toLowerCase().includes(q)))
      .slice(0, 1000).map((x) => ({ name: x.name, kind: x.kind, containerName: x.owner || x.detail, location: { uri: x.uri, range: x.range } }));
  });
  client.onRequest("holyphp/findReferences", async ({ name, excludeUris }) => {
    const entries = await buildWorkspaceIndex(), excluded = new Set(excludeUris || []), re = new RegExp(`\\b${name}\\b`, "g"), locations = [];
    for (const file of entries) {
      if (!file.text || excluded.has(file.uri)) continue;
      const code = stripNonCode(file.text), starts = lineStartsFor(code); let match;
      while ((match = re.exec(code)) && locations.length < 2000) {
        const start = positionAt(code, match.index, starts);
        locations.push({ uri: file.uri, range: { start, end: { line: start.line, character: start.character + name.length } } });
      }
      if (locations.length >= 2000) break;
    }
    return locations;
  });
  client.onRequest("holyphp/rename", async ({ name, newName, excludeUris }) => {
    const entries = await buildWorkspaceIndex(), excluded = new Set(excludeUris || []), re = new RegExp(`\\b${name}\\b`, "g"), changes = {};
    for (const file of entries) {
      if (!file.text || excluded.has(file.uri)) continue;
      const code = stripNonCode(file.text), starts = lineStartsFor(code), edits = [];
      let match;
      while ((match = re.exec(code))) {
        const start = positionAt(code, match.index, starts);
        edits.push({ range: { start, end: { line: start.line, character: start.character + name.length } }, newText: newName });
      }
      if (edits.length) changes[file.uri] = edits;
    }
    return changes;
  });
  client.onRequest("holyphp/workspaceImports", async ({ uri, prefix }) => {
    const entries = await buildWorkspaceIndex(), source = vscode.Uri.parse(uri), names = new Set();
    for (const file of entries) {
      if (!file.text || file.uri === uri || !file.uri.startsWith("file:")) continue;
      const target = vscode.Uri.parse(file.uri).fsPath;
      let relative = path.relative(path.dirname(source.fsPath), target).replace(/\\/g, "/").replace(/\.hphp$/i, "");
      if (!relative.startsWith(".")) relative = "./" + relative;
      if (relative.startsWith(prefix || "")) names.add(relative);
    }
    return [...names].sort((a, b) => a.localeCompare(b)).slice(0, 100);
  });
}

/* ---------------- live diagnostics (fallback & explicit check) ---------------- */

const TEMP_PREFIX = ".hphp-check-";
let tempSeq = 0;

function tempPathFor(doc) {
  const dir = doc.uri.scheme === "file" ? path.dirname(doc.uri.fsPath) : os.tmpdir();
  return path.join(dir, `${TEMP_PREFIX}${process.pid}-${++tempSeq}.hphp`);
}

function linesOf(doc) {
  const out = [];
  for (let i = 0; i < doc.lineCount; i++) out.push(doc.lineAt(i).text);
  return out;
}

class Checker {
  constructor(collection, status, log) {
    this.collection = collection;
    this.status = status;
    this.log = log;
    this.running = null;
    this.pending = new Map();
    this.timers = new Map();
    this.related = new Map();
    this.missingShown = false;
    this.nativeMode = false;
  }

  schedule(doc, immediate) {
    if (!doc || doc.languageId !== "holyphp") return;
    /* In native LSP mode, hphp lsp publishes live diagnostics directly on didOpen/didChange/didSave. */
    if (this.nativeMode && !immediate) return;
    if (!cfg().get("diagnostics", true)) {
      this.collection.delete(doc.uri);
      return;
    }
    if (!immediate && cfg().get("diagnosticsMode", "type") === "save") return;
    const key = doc.uri.toString();
    const t = this.timers.get(key);
    if (t) clearTimeout(t);
    const delay = immediate ? 0 : Math.max(0, cfg().get("diagnosticsDebounce", 300));
    this.timers.set(key, setTimeout(() => {
      this.timers.delete(key);
      this.enqueue(doc);
    }, delay));
  }

  enqueue(doc) {
    if (doc.isClosed) return;
    this.pending.set(doc.uri.toString(), { doc, version: doc.version });
    if (!this.running) this.drain();
  }

  drain() {
    for (const [key, job] of this.pending) {
      this.pending.delete(key);
      if (job.doc.isClosed) continue;
      this.run(job);
      return;
    }
  }

  run(job) {
    const doc = job.doc;
    const hphp = resolveCompilerPath();
    let target = doc.uri.fsPath || "";
    let temp = null;

    if (doc.isDirty || doc.uri.scheme !== "file") {
      temp = tempPathFor(doc);
      try {
        fs.writeFileSync(temp, doc.getText(), "utf8");
      } catch (e) {
        this.log(`cannot write ${temp}: ${e.message}`);
        this.drain();
        return;
      }
      target = temp;
    }

    const cwd = path.dirname(target);
    this.setStatus("$(sync~spin) HolyPHP");
    const child = execFile(
      hphp,
      ["check", target],
      { cwd, windowsHide: true, timeout: 10000 },
      (err, stdout, stderr) => {
        this.running = null;
        if (temp) { try { fs.unlinkSync(temp); } catch (_) { /* gone */ } }
        if (err && err.code === "ENOENT") {
          this.reportMissing(hphp);
          this.drain();
          return;
        }
        this.apply(doc, job.version, String(stdout || "") + String(stderr || ""), target);
        this.drain();
      }
    );
    this.running = { uri: doc.uri.toString(), child, temp };
  }

  apply(doc, version, output, target) {
    if (doc.isClosed) return;
    if (doc.version !== version && doc.isDirty) return;

    const entries = parseCompilerOutput(output);
    const lines = linesOf(doc);
    const byFile = new Map();

    for (const e of entries) {
      if (e.file && samePath(e.file, target)) {
        const r = rangeFor(lines, e.line, e.col, e.message);
        const d = new vscode.Diagnostic(
          new vscode.Range(r.line, r.start, r.line, r.end),
          e.message,
          e.severity === "warning" ? vscode.DiagnosticSeverity.Warning
            : e.severity === "note" ? vscode.DiagnosticSeverity.Information
              : vscode.DiagnosticSeverity.Error
        );
        d.source = "holyphp";
        const key = doc.uri.toString();
        if (!byFile.has(key)) byFile.set(key, []);
        byFile.get(key).push(d);
        continue;
      }
      if (!e.file) continue;

      const abs = path.isAbsolute(e.file) ? e.file : path.resolve(path.dirname(target), e.file);
      const uri = vscode.Uri.file(abs);
      const open = vscode.workspace.textDocuments.find(
        (d) => d.uri.scheme === "file" && samePath(d.uri.fsPath, abs));
      const fileLines = open ? linesOf(open) : (() => {
        try { return fs.readFileSync(abs, "utf8").split(/\r?\n/); } catch (_) { return []; }
      })();
      const r = rangeFor(fileLines, e.line, e.col, e.message);
      const d = new vscode.Diagnostic(
        new vscode.Range(r.line, r.start, r.line, r.end),
        e.message,
        e.severity === "warning" ? vscode.DiagnosticSeverity.Warning
          : vscode.DiagnosticSeverity.Error
      );
      d.source = "holyphp";
      const key = uri.toString();
      if (!byFile.has(key)) byFile.set(key, []);
      byFile.get(key).push(d);
    }

    const previous = this.related.get(doc.uri.toString()) || new Set();
    for (const key of previous) {
      if (!byFile.has(key)) this.collection.delete(vscode.Uri.parse(key));
    }
    this.related.set(doc.uri.toString(), new Set(byFile.keys()));

    if (!byFile.has(doc.uri.toString())) {
      this.collection.set(doc.uri, []);
    }
    for (const [key, diags] of byFile) {
      this.collection.set(vscode.Uri.parse(key), diags);
    }
    this.updateStatus();
  }

  reportMissing(hphp) {
    this.collection.clear();
    this.setStatus("$(alert) hphp not found");
    if (this.missingShown) return;
    this.missingShown = true;
    vscode.window.showWarningMessage(
      `HolyPHP: could not run "${hphp}". Set "holyphp.compilerPath" or "holyphp.hphpPath" to the compiler binary.`,
      "Open Settings"
    ).then((choice) => {
      if (choice === "Open Settings") {
        vscode.commands.executeCommand("workbench.action.openSettings", "holyphp.compilerPath");
      }
    });
  }

  setStatus(text) {
    this.status.text = text;
    this.status.show();
  }

  updateStatus() {
    const ed = vscode.window.activeTextEditor;
    if (!ed || ed.document.languageId !== "holyphp") {
      this.setStatus(this.nativeMode ? "$(zap) HolyPHP LSP" : "HolyPHP");
      return;
    }
    const diags = this.collection.get(ed.document.uri) || [];
    const errors = diags.filter((d) => d.severity === vscode.DiagnosticSeverity.Error).length;
    const warnings = diags.length - errors;
    if (errors) {
      this.status.text = `$(error) ${errors}` + (warnings ? ` $(warning) ${warnings}` : "");
      this.status.tooltip = `${errors} error(s), ${warnings} warning(s) — click to re-check`;
    } else if (warnings) {
      this.status.text = `$(warning) ${warnings}`;
      this.status.tooltip = `${warnings} warning(s) — click to re-check`;
    } else {
      this.status.text = this.nativeMode ? "$(check) HolyPHP LSP" : "$(check) HolyPHP";
      this.status.tooltip = this.nativeMode
        ? "Native HolyPHP LSP active — syntax, types, and borrows checked live"
        : "No problems — syntax, types, borrows and names check out";
    }
  }

  clear(doc) {
    const key = doc.uri.toString();
    const t = this.timers.get(key);
    if (t) { clearTimeout(t); this.timers.delete(key); }
    this.pending.delete(key);
    this.collection.delete(doc.uri);
    const prev = this.related.get(key);
    if (prev) for (const k of prev) this.collection.delete(vscode.Uri.parse(k));
    this.related.delete(key);
  }
}

function registerDiagnostics(ctx, log) {
  const collection = vscode.languages.createDiagnosticCollection("holyphp");
  ctx.subscriptions.push(collection);

  const status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Right, 100);
  status.command = "holyphp.check";
  status.text = "HolyPHP";
  status.tooltip = "Run the HolyPHP checker on this file";
  status.show();
  ctx.subscriptions.push(status);

  const checker = new Checker(collection, status, log);

  const recheckOthers = (changedUri) => {
    if (checker.nativeMode) return;
    const changed = changedUri ? changedUri.toString() : "";
    for (const other of vscode.workspace.textDocuments) {
      if (other.languageId === "holyphp" && other.uri.toString() !== changed) checker.schedule(other, true);
    }
  };
  const watcher = vscode.workspace.createFileSystemWatcher("**/*.hphp");
  ctx.subscriptions.push(
    watcher,
    watcher.onDidChange(recheckOthers),
    watcher.onDidCreate(recheckOthers),
    watcher.onDidDelete(recheckOthers)
  );

  ctx.subscriptions.push(
    vscode.workspace.onDidChangeTextDocument((e) => checker.schedule(e.document, false)),
    vscode.workspace.onDidSaveTextDocument((doc) => { checker.schedule(doc, true); recheckOthers(doc.uri); }),
    vscode.workspace.onDidOpenTextDocument((doc) => checker.schedule(doc, true)),
    vscode.workspace.onDidCloseTextDocument((doc) => checker.clear(doc)),
    vscode.window.onDidChangeActiveTextEditor(() => checker.updateStatus()),
    vscode.commands.registerCommand("holyphp.check", () => {
      const ed = vscode.window.activeTextEditor;
      if (!ed) {
        vscode.window.showWarningMessage("HolyPHP: open a .hphp file to check.");
        return;
      }
      checker.schedule(ed.document, true);
    })
  );

  ctx.subscriptions.push(
    vscode.workspace.onDidChangeConfiguration((e) => {
      if (!e.affectsConfiguration("holyphp")) return;
      nativeLspCache.clear();
      for (const doc of vscode.workspace.textDocuments) {
        if (doc.languageId === "holyphp") checker.schedule(doc, true);
      }
    })
  );

  for (const doc of vscode.workspace.textDocuments) checker.schedule(doc, true);

  return checker;
}

/* ---------------- CLI commands (Linux + Windows safe) ---------------- */

function getActiveHolyFile() {
  const ed = vscode.window.activeTextEditor;
  if (!ed || ed.document.languageId !== "holyphp") {
    vscode.window.showWarningMessage("HolyPHP: open a .hphp file first.");
    return null;
  }
  const file = ed.document.uri.fsPath;
  if (!file || ed.document.uri.scheme !== "file") {
    vscode.window.showWarningMessage("HolyPHP: save the file to disk first.");
    return null;
  }
  return { editor: ed, doc: ed.document, file };
}

function resolveRunTarget(resourceUri) {
  if (resourceUri && resourceUri.fsPath && (!resourceUri.scheme || resourceUri.scheme === "file")) {
    const docs = vscode.workspace.textDocuments || [];
    const doc = docs.find((d) => d.uri && d.uri.fsPath && samePath(d.uri.fsPath, resourceUri.fsPath)) || null;
    if (doc && doc.languageId !== "holyphp" && !/\.hphp$/i.test(resourceUri.fsPath)) {
      vscode.window.showWarningMessage("HolyPHP: open a .hphp file first.");
      return null;
    }
    return { doc, file: resourceUri.fsPath };
  }
  return getActiveHolyFile();
}

async function saveDirtyProjectFiles(targetDoc, projectRoot) {
  if (targetDoc && targetDoc.isDirty && typeof targetDoc.save === "function") {
    await targetDoc.save();
  }
  if (!projectRoot) return;
  const rootResolved = path.resolve(projectRoot);
  for (const doc of vscode.workspace.textDocuments || []) {
    if (!doc || !doc.isDirty || typeof doc.save !== "function") continue;
    if (doc === targetDoc) continue;
    if (doc.uri && doc.uri.fsPath && doc.languageId === "holyphp") {
      const rel = path.relative(rootResolved, path.resolve(doc.uri.fsPath));
      if (rel && !rel.startsWith("..") && !path.isAbsolute(rel)) {
        await doc.save();
      }
    }
  }
}

function runInHolyTerminal(filePath, projectRoot, logger) {
  const hphp = resolveCompilerPath();
  const term = (vscode.window.terminals || []).find((t) => t.name === "HolyPHP" && t.exitStatus === undefined) ||
    vscode.window.createTerminal("HolyPHP");
  const shellPath = (term.creationOptions && term.creationOptions.shellPath) ||
    (vscode.env && vscode.env.shell) || "";
  const shellKind = detectShellKind(shellPath);
  const cmd = buildRunCommand({ compilerPath: hphp, filePath, projectRoot, shellKind });
  term.show();
  logger.log(`run: ${cmd}`);
  term.sendText(cmd);
}

function registerCommands(ctx, logger, restartLspFn) {
  /* Run project entrypoint (if inside a HolyPHP project) or current file */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.run", async (resourceUri) => {
      const target = resolveRunTarget(resourceUri);
      if (!target) return;
      const project = findHolyPhpProject(target.file, getWorkspaceRoot());
      await saveDirtyProjectFiles(target.doc, project ? project.root : "");
      runInHolyTerminal(project ? project.entry : target.file, project ? project.root : "", logger);
    })
  );

  /* Run strictly the active .hphp file */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.runFile", async (resourceUri) => {
      const target = resolveRunTarget(resourceUri);
      if (!target) return;
      await saveDirtyProjectFiles(target.doc, "");
      runInHolyTerminal(target.file, "", logger);
    })
  );

  /* Build native executable */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.build", async () => {
      const target = getActiveHolyFile();
      if (!target) return;
      if (target.doc.isDirty && typeof target.doc.save === "function") {
        await target.doc.save();
      }
      logger.log(`building ${target.file}...`);
      const res = await runCompilerAsync(["build", target.file], path.dirname(target.file), 60000);
      const out = (res.stdout + "\n" + res.stderr).trim();
      if (out) logger.log(out);
      if (res.ok) {
        if (typeof vscode.window.showInformationMessage === "function") {
          vscode.window.showInformationMessage(`HolyPHP: built ${path.basename(target.file)} successfully.`);
        }
      } else {
        logger.show();
        vscode.window.showWarningMessage(`HolyPHP build failed (exit ${res.code}). See HolyPHP Output for details.`);
      }
    })
  );

  /* Format current file */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.format", async () => {
      const ed = vscode.window.activeTextEditor;
      if (!ed || ed.document.languageId !== "holyphp") {
        vscode.window.showWarningMessage("HolyPHP: open a .hphp file to format.");
        return;
      }
      const doc = ed.document;
      const original = doc.getText();
      let formatted = null;
      if (doc.uri.scheme === "file" && doc.uri.fsPath) {
        const tmp = tempPathFor(doc);
        try {
          fs.writeFileSync(tmp, original, "utf8");
          const res = await runCompilerAsync(["fmt", "--stdout", tmp], path.dirname(tmp), 10000);
          if (res.ok && res.stdout.length > 0) formatted = res.stdout;
        } catch (e) {
          logger.log(`fmt fallback: ${e.message}`);
        } finally {
          try { fs.unlinkSync(tmp); } catch (_) { /* ignore */ }
        }
      }
      if (!formatted) {
        formatted = formatIndentation(original, 4, true);
      }
      if (formatted === original) return;
      if (typeof ed.edit === "function") {
        await ed.edit((eb) => {
          const fullRange = new vscode.Range(doc.positionAt(0), doc.positionAt(original.length));
          eb.replace(fullRange, formatted);
        });
      }
    })
  );

  /* Show IR (hphp emit) */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.showIr", async () => {
      const target = getActiveHolyFile();
      if (!target) return;
      if (target.doc.isDirty && typeof target.doc.save === "function") await target.doc.save();
      const res = await runCompilerAsync(["emit", target.file], path.dirname(target.file), 30000);
      if (!res.ok) {
        logger.log(res.stderr || res.stdout);
        logger.show();
        vscode.window.showWarningMessage("HolyPHP: failed to emit IR. See HolyPHP Output.");
        return;
      }
      const doc = await vscode.workspace.openTextDocument({ language: "plaintext", content: res.stdout });
      await vscode.window.showTextDocument(doc, { preview: true, viewColumn: vscode.ViewColumn ? vscode.ViewColumn.Beside : undefined });
    })
  );

  /* Show Assembly (hphp emit --asm) */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.showAsm", async () => {
      const target = getActiveHolyFile();
      if (!target) return;
      if (target.doc.isDirty && typeof target.doc.save === "function") await target.doc.save();
      const res = await runCompilerAsync(["emit", "--asm", target.file], path.dirname(target.file), 30000);
      if (!res.ok) {
        logger.log(res.stderr || res.stdout);
        logger.show();
        vscode.window.showWarningMessage("HolyPHP: failed to emit assembly. See HolyPHP Output.");
        return;
      }
      const doc = await vscode.workspace.openTextDocument({ language: "plaintext", content: res.stdout });
      await vscode.window.showTextDocument(doc, { preview: true, viewColumn: vscode.ViewColumn ? vscode.ViewColumn.Beside : undefined });
    })
  );

  /* Create Project */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.createProject", async () => {
      if (typeof vscode.window.showInputBox !== "function") return;
      const name = await vscode.window.showInputBox({ prompt: "New HolyPHP project name", placeHolder: "my-app" });
      if (!name || !name.trim()) return;
      const cwd = getWorkspaceRoot() || os.homedir();
      const res = await runCompilerAsync(["create", name.trim()], cwd, 30000);
      logger.log((res.stdout + "\n" + res.stderr).trim() || `created project ${name.trim()}`);
      logger.show();
      if (!res.ok) {
        vscode.window.showWarningMessage(`HolyPHP: failed to create project "${name.trim()}".`);
      }
    })
  );

  /* Install Package */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.installPackage", async () => {
      if (typeof vscode.window.showInputBox !== "function") return;
      const pkg = await vscode.window.showInputBox({ prompt: "HolyPHP package name (e.g. ui or pkg@1.0.0)", placeHolder: "ui" });
      if (!pkg || !pkg.trim()) return;
      const cwd = getWorkspaceRoot() || process.cwd();
      logger.log(`installing package ${pkg.trim()}...`);
      const res = await runCompilerAsync(["install", pkg.trim()], cwd, 60000);
      logger.log((res.stdout + "\n" + res.stderr).trim());
      logger.show();
      if (!res.ok) {
        vscode.window.showWarningMessage(`HolyPHP: failed to install "${pkg.trim()}". See HolyPHP Output.`);
      }
    })
  );

  /* Doctor */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.doctor", async () => {
      const hphp = resolveCompilerPath();
      const nativeOk = supportsNativeLsp(hphp);
      const ver = await runCompilerAsync(["version"], getWorkspaceRoot() || process.cwd(), 5000);
      const docRes = await runCompilerAsync(["doctor"], getWorkspaceRoot() || process.cwd(), 10000);
      logger.log("=== HolyPHP Doctor ===");
      logger.log(`Compiler path: ${hphp}`);
      logger.log(`Version: ${ver.ok ? ver.stdout.trim() : "unavailable (" + ver.code + ")"}`);
      logger.log(`Native LSP (hphp lsp): ${nativeOk ? "supported" : "not supported (using fallback Node.js LSP)"}`);
      logger.log(`LSP mode setting: ${cfg().get("lspMode", "auto")}`);
      if (docRes.stdout.trim()) logger.log(docRes.stdout.trim());
      if (docRes.stderr.trim() && !docRes.ok) logger.log(docRes.stderr.trim());
      logger.show();
    })
  );

  /* Restart Language Server */
  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.restartLsp", async () => {
      nativeLspCache.clear();
      logger.log("restarting HolyPHP language server...");
      await restartLspFn();
    })
  );
}

/* ---------------- LSP client startup (native-first with fallback) ---------------- */

function contextPath(ctx, name) { return path.join(ctx.extensionPath, name); }

function startLanguageClient(ctx, logger, checker) {
  const mode = String(cfg().get("lspMode", "auto") || "auto");
  const hphp = resolveCompilerPath();
  const useNative = mode === "native" || (mode === "auto" && supportsNativeLsp(hphp));

  const clientOptions = {
    documentSelector: [
      { scheme: "file", language: "holyphp" },
      { scheme: "untitled", language: "holyphp" },
    ],
    synchronize: { fileEvents: vscode.workspace.createFileSystemWatcher("**/*.hphp") },
    outputChannel: logger.channel || undefined,
  };

  let serverOptions;
  if (useNative) {
    logger.log(`starting native HolyPHP LSP: "${hphp}" lsp`);
    serverOptions = {
      command: hphp,
      args: ["lsp"],
      options: { cwd: getWorkspaceRoot() || process.cwd(), env: process.env },
    };
    checker.nativeMode = true;
    checker.updateStatus();
  } else {
    const bundlePath = contextPath(ctx, "server.bundle.js");
    const serverModule = fs.existsSync(bundlePath) ? bundlePath : contextPath(ctx, "server.js");
    logger.log(`starting fallback Node.js HolyPHP LSP: ${serverModule}`);
    serverOptions = {
      run: { module: serverModule, transport: TransportKind.stdio },
      debug: { module: serverModule, transport: TransportKind.stdio, options: { execArgv: ["--nolazy", "--inspect=6009"] } },
    };
    checker.nativeMode = false;
    checker.updateStatus();
  }

  const client = new LanguageClient("holyphp", "HolyPHP Language Server", serverOptions, clientOptions);
  registerServerWorkspaceRequests(client);
  activeClient = client;
  ctx.subscriptions.push(client);

  client.start().then(
    () => logger.log(useNative ? "native language server ready" : "language server ready"),
    (err) => {
      logger.log("language server failed: " + ((err && err.stack) || err));
      if (useNative && mode === "auto") {
        logger.log("native LSP failed to start — falling back to built-in Node.js LSP");
        nativeLspCache.set(hphp, false);
        checker.nativeMode = false;
        checker.updateStatus();
        startLanguageClient(ctx, logger, checker);
      }
    }
  );
  logger.log("language server started");
  return client;
}

/* ---------------- Material Icon Theme companion sync ---------------- */

async function setWorkbenchIconTheme(themeId) {
  const wbCfg = vscode.workspace.getConfiguration("workbench");
  if (!wbCfg || typeof wbCfg.update !== "function") return false;
  const target = vscode.ConfigurationTarget ? vscode.ConfigurationTarget.Global : true;
  await wbCfg.update("iconTheme", themeId, target);
  return true;
}

function getWorkbenchIconTheme() {
  const wbCfg = vscode.workspace.getConfiguration("workbench");
  return wbCfg && typeof wbCfg.get === "function" ? wbCfg.get("iconTheme") : undefined;
}

function registerIconThemeSupport(ctx, logger) {
  const markPrompted = () => {
    if (ctx.globalState && typeof ctx.globalState.update === "function") {
      Promise.resolve(ctx.globalState.update("holyphp.materialPromptDismissed", true)).catch(() => {});
    }
  };

  ctx.subscriptions.push(
    vscode.commands.registerCommand("holyphp.enableMaterialIconTheme", async () => {
      let result;
      try {
        result = syncMaterialIconTheme({ extensionPath: ctx.extensionPath, vscode, force: true });
      } catch (err) {
        logger.log(`icon theme sync failed: ${err.message}`);
        vscode.window.showWarningMessage(`HolyPHP: failed to sync Material Icon Theme (${err.message}).`);
        return;
      }

      if (result.synced) {
        await setWorkbenchIconTheme(HOLYPHP_THEME_ID);
        markPrompted();
        logger.log(`synced Material Icon Theme v${result.version} -> ${result.themePath}`);
        if (typeof vscode.window.showInformationMessage === "function") {
          vscode.window.showInformationMessage(
            `HolyPHP: Enabled Material Icon Theme + HolyPHP (v${result.version}) for .hphp files.`
          );
        }
        return;
      }

      const choice = typeof vscode.window.showInformationMessage === "function"
        ? await vscode.window.showInformationMessage(
            "HolyPHP: PKief.material-icon-theme was not found locally. Use the built-in HolyPHP icon theme or install Material Icon Theme first.",
            "Enable Basic HolyPHP Icon",
            "Install Material Icon Theme"
          )
        : undefined;
      if (choice === "Enable Basic HolyPHP Icon") {
        await setWorkbenchIconTheme(HOLYPHP_THEME_ID);
        markPrompted();
      } else if (choice === "Install Material Icon Theme") {
        vscode.commands.executeCommand("extension.open", MATERIAL_EXT_ID);
      }
    })
  );

  const maybeSyncOrPrompt = () => {
    const currentTheme = getWorkbenchIconTheme();
    if (currentTheme === HOLYPHP_THEME_ID) {
      try {
        const res = syncMaterialIconTheme({ extensionPath: ctx.extensionPath, vscode });
        if (res.synced && !res.upToDate) {
          logger.log(`auto-resynced Material Icon Theme v${res.version} into ${res.themePath}`);
        }
      } catch (err) {
        logger.log(`icon theme auto-resync failed: ${err.message}`);
      }
      return;
    }

    if (currentTheme === "material-icon-theme") {
      const alreadyPrompted = ctx.globalState && typeof ctx.globalState.get === "function"
        ? ctx.globalState.get("holyphp.materialPromptDismissed", false)
        : true;
      if (alreadyPrompted) return;
      const found = findMaterialIconThemeExtension({ vscode });
      if (!found) return;
      if (typeof vscode.window.showInformationMessage !== "function") return;
      Promise.resolve(
        vscode.window.showInformationMessage(
          "HolyPHP: Material Icon Theme is active. Enable the HolyPHP halo icon for .hphp files alongside Material icons?",
          "Enable",
          "Not now"
        )
      ).then((choice) => {
        markPrompted();
        if (choice === "Enable") {
          vscode.commands.executeCommand("holyphp.enableMaterialIconTheme");
        }
      }, () => {});
    }
  };

  maybeSyncOrPrompt();

  if (vscode.extensions && typeof vscode.extensions.onDidChange === "function") {
    ctx.subscriptions.push(
      vscode.extensions.onDidChange(() => {
        if (getWorkbenchIconTheme() === HOLYPHP_THEME_ID) {
          maybeSyncOrPrompt();
        }
      })
    );
  }
}

/* ---------------- activation / deactivation ---------------- */

function activate(ctx) {
  const logger = createLogger();
  const log = (msg) => logger.log(msg);
  registerBuiltinReference(ctx);
  registerIndexInvalidation(ctx);
  const checker = registerDiagnostics(ctx, log);

  const restartLsp = async () => {
    if (activeClient && typeof activeClient.stop === "function") {
      try { await activeClient.stop(); } catch (_) { /* ignore */ }
    }
    activeClient = null;
    startLanguageClient(ctx, logger, checker);
  };

  registerCommands(ctx, logger, restartLsp);
  registerIconThemeSupport(ctx, logger);
  startLanguageClient(ctx, logger, checker);
}

function deactivate() {
  if (activeClient && typeof activeClient.stop === "function") {
    const c = activeClient;
    activeClient = null;
    return c.stop();
  }
  return undefined;
}

module.exports = {
  activate,
  deactivate,
  _internals: { Checker, parseCompilerOutput, rangeFor, resolveCompilerPath, supportsNativeLsp, resolveRunTarget },
};
