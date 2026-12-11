/* server.js — Zero-dependency HolyPHP Language Server (LSP 3.17).
 *
 * Used automatically as the fallback when the installed `hphp` binary does not
 * support native `hphp lsp` (HolyPHP < 2.1.0), or when `holyphp.lspMode` is set
 * to "fallback". Runs on plain Node.js with zero external npm runtime
 * dependencies so it starts in ~10ms and never fails due to missing modules.
 */
"use strict";

const fs = require("fs");
const path = require("path");
const { fileURLToPath, pathToFileURL } = require("url");

const data = require("./lib/data");
const { collectSymbols, variableType, enclosingClass } = require("./lib/symbols");
const { stripNonCode, lineStarts, positionAt, offsetAt } = require("./lib/text");
const { completionContext, buildItems, replaceStart, resolveReceiver, classMembers } = require("./lib/complete");
const { hoverFor, findClassInChain } = require("./lib/hover");
const { signatureAt } = require("./lib/signature");
const { formatIndentation } = require("./lib/format");

/* ---------------- LSP enums ---------------- */

const CompletionItemKind = {
  Text: 1, Method: 2, Function: 3, Constructor: 4, Field: 5, Variable: 6,
  Class: 7, Interface: 8, Module: 9, Property: 10, Unit: 11, Value: 12,
  Enum: 13, Keyword: 14, Snippet: 15, Color: 16, File: 17, Reference: 18,
  Folder: 19, EnumMember: 20, Constant: 21, Struct: 22, TypeParameter: 25,
};

const SymbolKind = {
  File: 1, Module: 2, Namespace: 3, Package: 4, Class: 5, Method: 6,
  Property: 7, Field: 8, Constructor: 9, Enum: 10, Interface: 11,
  Function: 12, Variable: 13, Constant: 14, EnumMember: 22, Struct: 23,
};

const kindMap = {
  variable: CompletionItemKind.Variable,
  function: CompletionItemKind.Function,
  method: CompletionItemKind.Method,
  field: CompletionItemKind.Field,
  class: CompletionItemKind.Class,
  constant: CompletionItemKind.Constant,
  keyword: CompletionItemKind.Keyword,
  type: CompletionItemKind.TypeParameter,
};

/* ---------------- document store ---------------- */

class Doc {
  constructor(uri, text, version) {
    this.uri = uri;
    this.text = text;
    this.version = version || 1;
    this._starts = null;
    this._symbols = null;
  }
  getText() { return this.text; }
  starts() {
    if (!this._starts) this._starts = lineStarts(this.text);
    return this._starts;
  }
  positionAt(offset) {
    return positionAt(this.text, Math.max(0, Math.min(offset, this.text.length)), this.starts());
  }
  offsetAt(pos) {
    return offsetAt(this.text, pos.line, pos.character, this.starts());
  }
  symbols() {
    if (!this._symbols) this._symbols = collectSymbols(this.text);
    return this._symbols;
  }
  applyChanges(changes) {
    let text = this.text;
    for (const ch of changes || []) {
      if (!ch.range) {
        text = ch.text;
      } else {
        const starts = lineStarts(text);
        const start = offsetAt(text, ch.range.start.line, ch.range.start.character, starts);
        const end = offsetAt(text, ch.range.end.line, ch.range.end.character, starts);
        text = text.slice(0, start) + ch.text + text.slice(end);
      }
    }
    this.text = text;
    this._starts = null;
    this._symbols = null;
  }
}

const docs = new Map();       // uri -> Doc
const diskCache = new Map();  // fsPath -> { mtimeMs, text, symbols }
let shutdownRequested = false;

/* ---------------- JSON-RPC 2.0 stdio transport ---------------- */

let nextReqId = 1;
const pendingClientRequests = new Map();

function sendRaw(obj) {
  const body = Buffer.from(JSON.stringify(obj), "utf8");
  const header = Buffer.from(`Content-Length: ${body.length}\r\n\r\n`, "ascii");
  process.stdout.write(Buffer.concat([header, body]));
}

function sendResult(id, result) {
  sendRaw({ jsonrpc: "2.0", id, result });
}

function sendError(id, code, message) {
  sendRaw({ jsonrpc: "2.0", id, error: { code, message } });
}

function sendClientRequest(method, params, timeoutMs = 1500) {
  const id = nextReqId++;
  return new Promise((resolve) => {
    const timer = setTimeout(() => {
      pendingClientRequests.delete(id);
      resolve(null);
    }, timeoutMs);
    pendingClientRequests.set(id, { resolve, timer });
    try {
      sendRaw({ jsonrpc: "2.0", id, method, params });
    } catch (_) {
      clearTimeout(timer);
      pendingClientRequests.delete(id);
      resolve(null);
    }
  });
}

/* ---------------- cross-file import symbol resolution ---------------- */

function uriToFsPath(uri) {
  try {
    if (String(uri).startsWith("file://")) return fileURLToPath(uri);
  } catch (_) { /* non-standard test URI */ }
  return String(uri).replace(/^file:\/\//, "");
}

function fsPathToUri(p) {
  try {
    return pathToFileURL(path.resolve(p)).toString();
  } catch (_) {
    return "file://" + p.replace(/\\/g, "/");
  }
}

function resolveImportPath(fromUri, spec) {
  if (!spec) return "";
  const fromPath = uriToFsPath(fromUri);
  const dir = path.dirname(fromPath);
  const withExt = /\.[A-Za-z0-9]+$/.test(spec) ? spec : spec + ".hphp";
  const candidates = [];
  if (spec.startsWith(".") || path.isAbsolute(spec)) {
    candidates.push(path.resolve(dir, withExt));
  } else {
    candidates.push(path.resolve(dir, withExt));
    candidates.push(path.resolve(dir, "lib", withExt));
    candidates.push(path.resolve(dir, ".hphp", "packages", withExt));
  }
  for (const c of candidates) {
    try {
      if (fs.existsSync(c) && fs.statSync(c).isFile()) return c;
    } catch (_) { /* ignore */ }
  }
  return "";
}

function readDiskSymbols(fsPath) {
  try {
    const st = fs.statSync(fsPath);
    const cached = diskCache.get(fsPath);
    if (cached && cached.mtimeMs === st.mtimeMs) return cached;
    const text = fs.readFileSync(fsPath, "utf8");
    const entry = { mtimeMs: st.mtimeMs, text, symbols: collectSymbols(text), uri: fsPathToUri(fsPath) };
    diskCache.set(fsPath, entry);
    return entry;
  } catch (_) {
    return null;
  }
}

/* Collect symbols for `doc` merged with any transitively imported files (open or on disk). */
function mergedSymbolsFor(doc) {
  const own = doc.symbols();
  const classes = [...own.classes];
  const functions = [...own.functions];
  const constants = [...own.constants];
  const imports = [...own.imports];
  const variables = [...own.variables];
  const seenFiles = new Set([doc.uri]);
  const extraDocs = [];

  const queue = own.imports.map((imp) => ({ fromUri: doc.uri, spec: imp.name }));
  let steps = 0;
  while (queue.length && steps < 32) {
    steps++;
    const { fromUri, spec } = queue.shift();
    const resolved = resolveImportPath(fromUri, spec);
    if (!resolved) continue;
    const uri = fsPathToUri(resolved);
    if (seenFiles.has(uri)) continue;
    seenFiles.add(uri);

    const openDoc = docs.get(uri);
    const entry = openDoc
      ? { uri, text: openDoc.getText(), symbols: openDoc.symbols(), doc: openDoc }
      : readDiskSymbols(resolved);
    if (!entry) continue;
    extraDocs.push(entry);
    for (const c of entry.symbols.classes) classes.push({ ...c, _uri: uri, _text: entry.text });
    for (const f of entry.symbols.functions) functions.push({ ...f, _uri: uri, _text: entry.text });
    for (const k of entry.symbols.constants) constants.push({ ...k, _uri: uri, _text: entry.text });
    for (const imp of entry.symbols.imports) queue.push({ fromUri: uri, spec: imp.name });
  }

  return { classes, functions, constants, imports, variables, _extraDocs: extraDocs };
}

/* ---------------- symbol & navigation helpers ---------------- */

function rangeAt(doc, offset, length) {
  const start = doc.positionAt(offset);
  return { start, end: doc.positionAt(offset + length) };
}

function rangeInText(text, offset, length) {
  const starts = lineStarts(text);
  const start = positionAt(text, offset, starts);
  return { start, end: positionAt(text, offset + length, starts) };
}

function wordAt(doc, position) {
  const text = doc.getText();
  const offset = doc.offsetAt(position);
  const re = /[A-Za-z_]\w*/g;
  let m;
  while ((m = re.exec(text))) {
    if (offset >= m.index && offset <= m.index + m[0].length) {
      return { name: m[0], start: m.index, end: m.index + m[0].length };
    }
  }
  return null;
}

function flatSymbolsFor(doc) {
  const s = doc.symbols();
  const result = [];
  for (const c of s.classes) {
    result.push({ name: c.name, detail: c.kind, kind: c.kind === "enum" ? SymbolKind.Enum : c.kind === "interface" ? SymbolKind.Interface : SymbolKind.Class, line: c.line, nameOffset: c.nameOffset });
    for (const m of c.methods) result.push({ name: m.name, detail: `${c.name}::${m.name}(${m.paramsRaw || ""}): ${m.ret}`, kind: SymbolKind.Method, line: m.line, nameOffset: m.nameOffset, owner: c.name });
    for (const f of c.fields) result.push({ name: f.name, detail: `${c.name}.$${f.name}: ${f.type}`, kind: SymbolKind.Field, line: f.line, nameOffset: f.nameOffset, owner: c.name });
    for (const k of c.constants) result.push({ name: k.name, detail: `${c.name}::${k.name}`, kind: k.enumCase ? SymbolKind.EnumMember : SymbolKind.Constant, line: k.line, nameOffset: k.nameOffset, owner: c.name });
  }
  for (const f of s.functions) result.push({ name: f.name, detail: `(${f.paramsRaw || ""}): ${f.ret}`, kind: SymbolKind.Function, line: f.line, nameOffset: f.nameOffset });
  for (const c of s.constants) result.push({ name: c.name, detail: "constant", kind: SymbolKind.Constant, line: c.line, nameOffset: c.nameOffset });
  return result;
}

function editDistance(a, b) {
  const row = Array.from({ length: b.length + 1 }, (_, i) => i);
  for (let i = 1; i <= a.length; i++) {
    let prev = row[0];
    row[0] = i;
    for (let j = 1; j <= b.length; j++) {
      const old = row[j];
      row[j] = Math.min(row[j] + 1, row[j - 1] + 1, prev + (a[i - 1] === b[j - 1] ? 0 : 1));
      prev = old;
    }
  }
  return row[b.length];
}

/* ---------------- LSP request handlers ---------------- */

function handleInitialize() {
  return {
    capabilities: {
      textDocumentSync: { openClose: true, change: 2, save: { includeText: false } },
      completionProvider: { triggerCharacters: ["$", ">", ":", "\"", "'", "/"], resolveProvider: false },
      hoverProvider: true,
      signatureHelpProvider: { triggerCharacters: ["(", ","], retriggerCharacters: [","] },
      documentSymbolProvider: true,
      workspaceSymbolProvider: true,
      definitionProvider: true,
      referencesProvider: true,
      renameProvider: { prepareProvider: true },
      codeActionProvider: { codeActionKinds: ["quickfix"] },
      documentFormattingProvider: true,
      inlayHintProvider: true,
    },
    serverInfo: { name: "HolyPHP Language Server", version: "0.4.0" },
  };
}

function handleDocumentFormatting({ textDocument, options }) {
  const doc = docs.get(textDocument.uri);
  if (!doc) return [];
  const opts = options || {};
  const formatted = formatIndentation(doc.getText(), opts.tabSize, opts.insertSpaces);
  if (formatted === doc.getText()) return [];
  return [{ range: { start: { line: 0, character: 0 }, end: doc.positionAt(doc.getText().length) }, newText: formatted }];
}

function handleCodeAction({ textDocument, context }) {
  const doc = docs.get(textDocument.uri);
  if (!doc) return [];
  const local = mergedSymbolsFor(doc);
  const knownFunctions = [...data.load().builtins.filter((b) => !b.constant).map((b) => b.name), ...local.functions.map((f) => f.name)];
  const knownVariables = local.variables.map((v) => "$" + v.name);
  const knownTypes = local.classes.map((c) => c.name);
  const actions = [];
  for (const diagnostic of (context && context.diagnostics) || []) {
    const candidates = [];
    let m = /undefined function ['"]?([A-Za-z_]\w*)\(\)/i.exec(diagnostic.message);
    if (m) candidates.push({ bad: m[1], known: knownFunctions });
    m = /undefined variable \$([A-Za-z_]\w*)/i.exec(diagnostic.message);
    if (m) candidates.push({ bad: "$" + m[1], known: knownVariables });
    m = /unknown type ['"]?([A-Za-z_]\w*)/i.exec(diagnostic.message);
    if (m) candidates.push({ bad: m[1], known: knownTypes });
    for (const { bad, known } of candidates) {
      const ranked = [...new Set(known)]
        .map((name) => ({ name, score: editDistance(bad.toLowerCase(), name.toLowerCase()) }))
        .filter((item) => item.score > 0 && item.score <= Math.min(3, Math.max(1, Math.floor(bad.length / 2))))
        .sort((a, b) => a.score - b.score || a.name.localeCompare(b.name));
      for (const suggestion of ranked.slice(0, 3)) {
        actions.push({
          title: `Replace with '${suggestion.name}'`,
          kind: "quickfix",
          diagnostics: [diagnostic],
          edit: { changes: { [doc.uri]: [{ range: diagnostic.range, newText: suggestion.name }] } },
        });
      }
    }
  }
  return actions;
}

async function handleCompletion(params) {
  const doc = docs.get(params.textDocument.uri);
  if (!doc) return [];
  const text = doc.getText();
  const offset = doc.offsetAt(params.position);
  const symbols = mergedSymbolsFor(doc);
  const importPrefix = /\bimport\s+["']([^"']*)$/.exec(text.slice(0, offset));
  if (importPrefix) {
    const names = (await sendClientRequest("holyphp/workspaceImports", { uri: doc.uri, prefix: importPrefix[1] })) || [];
    const start = doc.positionAt(offset - importPrefix[1].length);
    return names.map((name) => ({
      label: name,
      kind: CompletionItemKind.File,
      detail: "HolyPHP project module",
      textEdit: { range: { start, end: params.position }, newText: name },
      insertText: name,
      sortText: name,
    }));
  }
  const varRange = { start: doc.positionAt(replaceStart(text, offset)), end: params.position };
  return buildItems(completionContext(text, offset), symbols, text, offset).map((it) => ({
    label: it.label,
    kind: kindMap[it.kind] || CompletionItemKind.Text,
    detail: it.detail,
    documentation: it.documentation ? { kind: "markdown", value: it.documentation } : undefined,
    insertText: it.insertText,
    insertTextFormat: it.snippet ? 2 : 1,
    sortText: it.sortText,
    ...(!it.snippet && it.insertText && it.insertText.startsWith("$")
      ? { textEdit: { range: varRange, newText: it.insertText }, filterText: it.insertText }
      : {}),
  }));
}

function handleHover(params) {
  const doc = docs.get(params.textDocument.uri);
  if (!doc) return null;
  const symbols = mergedSymbolsFor(doc);
  const h = hoverFor(doc.getText(), doc.offsetAt(params.position), symbols);
  return h ? { contents: { kind: "markdown", value: h.markdown } } : null;
}

function handleSignatureHelp(params) {
  const doc = docs.get(params.textDocument.uri);
  if (!doc) return null;
  const text = doc.getText();
  const offset = doc.offsetAt(params.position);
  const call = signatureAt(text, offset);
  if (!call) return null;
  const symbols = mergedSymbolsFor(doc);

  if (call.kind === "method" || call.kind === "static") {
    const clsName = resolveReceiver(symbols, text, call.receiver, offset);
    const found = clsName ? findClassInChain(symbols, clsName, call.name) : null;
    if (found && found.kind === "method") {
      const m = found.member;
      const label = `${found.owner.name}::${m.name}(${m.paramsRaw || ""}): ${m.ret}`;
      const paramsInfo = m.params || [];
      return {
        signatures: [{
          label,
          documentation: m.doc ? { kind: "markdown", value: m.doc } : undefined,
          parameters: paramsInfo.map((p) => ({ label: p.name + (p.type ? `: ${p.type}` : "") })),
        }],
        activeSignature: 0,
        activeParameter: Math.min(call.active, Math.max(0, paramsInfo.length - 1)),
      };
    }
    return null;
  }

  if (call.kind === "new") {
    const found = findClassInChain(symbols, call.name, "__construct");
    if (found && found.kind === "method") {
      const m = found.member;
      const label = `new ${found.owner.name}(${m.paramsRaw || ""})`;
      const paramsInfo = m.params || [];
      return {
        signatures: [{
          label,
          documentation: m.doc ? { kind: "markdown", value: m.doc } : undefined,
          parameters: paramsInfo.map((p) => ({ label: p.name + (p.type ? `: ${p.type}` : "") })),
        }],
        activeSignature: 0,
        activeParameter: Math.min(call.active, Math.max(0, paramsInfo.length - 1)),
      };
    }
    return null;
  }

  const b = data.builtin(call.name);
  const fn = symbols.functions.find((f) => f.name === call.name);
  if (!b && !fn) return null;
  const label = b ? b.sig : `function ${fn.name}(${fn.paramsRaw || ""}): ${fn.ret}`;
  const paramsInfo = b ? b.params : fn.params;
  const documentation = b ? b.desc : (fn.doc ? { kind: "markdown", value: fn.doc } : undefined);
  return {
    signatures: [{
      label,
      documentation,
      parameters: paramsInfo.map((p) => ({
        label: p.name + (p.type ? `: ${p.type}` : ""),
        documentation: b && b.params && (b.params.find((x) => x.name === p.name) || {}).description,
      })),
    }],
    activeSignature: 0,
    activeParameter: Math.min(call.active, Math.max(0, paramsInfo.length - 1)),
  };
}

function handleDocumentSymbol({ textDocument }) {
  const doc = docs.get(textDocument.uri);
  if (!doc) return [];
  const s = doc.symbols();
  const out = [];
  for (const c of s.classes) {
    const clsRange = { start: doc.positionAt(c.offset), end: doc.positionAt(Math.min(c.endOffset + 1, doc.text.length)) };
    const selRange = rangeAt(doc, c.nameOffset, c.name.length);
    const children = [];
    for (const m of c.methods) {
      const r = rangeAt(doc, m.nameOffset, m.name.length);
      children.push({ name: m.name, detail: `(${m.paramsRaw || ""}): ${m.ret}`, kind: SymbolKind.Method, range: r, selectionRange: r });
    }
    for (const f of c.fields) {
      const r = rangeAt(doc, f.nameOffset, f.name.length);
      children.push({ name: "$" + f.name, detail: f.type, kind: SymbolKind.Field, range: r, selectionRange: r });
    }
    for (const k of c.constants) {
      const r = rangeAt(doc, k.nameOffset, k.name.length);
      children.push({ name: k.name, detail: k.enumCase ? "case" : "const", kind: k.enumCase ? SymbolKind.EnumMember : SymbolKind.Constant, range: r, selectionRange: r });
    }
    out.push({
      name: c.name,
      detail: c.kind,
      kind: c.kind === "enum" ? SymbolKind.Enum : c.kind === "interface" ? SymbolKind.Interface : c.kind === "struct" ? SymbolKind.Struct : SymbolKind.Class,
      range: clsRange,
      selectionRange: selRange,
      children,
    });
  }
  for (const f of s.functions) {
    const r = rangeAt(doc, f.nameOffset, f.name.length);
    out.push({ name: f.name, detail: `(${f.paramsRaw || ""}): ${f.ret}`, kind: SymbolKind.Function, range: r, selectionRange: r });
  }
  for (const c of s.constants) {
    const r = rangeAt(doc, c.nameOffset, c.name.length);
    out.push({ name: c.name, detail: "constant", kind: SymbolKind.Constant, range: r, selectionRange: r });
  }
  return out;
}

async function handleWorkspaceSymbol({ query }) {
  const out = [];
  const openUris = new Set(docs.keys());
  for (const doc of docs.values()) {
    for (const s of flatSymbolsFor(doc)) {
      if (!query || s.name.toLowerCase().includes(query.toLowerCase())) {
        out.push({
          name: s.name,
          kind: s.kind,
          containerName: s.detail,
          location: { uri: doc.uri, range: { start: { line: s.line, character: 0 }, end: { line: s.line, character: s.name.length } } },
        });
      }
    }
  }
  const closed = await sendClientRequest("holyphp/findWorkspaceSymbols", { query: query || "", excludeUris: [...openUris] });
  return out.concat(closed || []);
}

async function handleDefinition({ textDocument, position }) {
  const doc = docs.get(textDocument.uri);
  if (!doc) return null;
  const text = doc.getText();
  const offset = doc.offsetAt(position);

  /* Import path navigation: jump directly to imported file */
  const lineStart = text.lastIndexOf("\n", offset - 1) + 1;
  const lineEnd = text.indexOf("\n", offset);
  const lineStr = text.slice(lineStart, lineEnd < 0 ? text.length : lineEnd);
  const impMatch = /\bimport\s+["']([^"']+)["']/.exec(lineStr);
  if (impMatch) {
    const resolved = resolveImportPath(doc.uri, impMatch[1]);
    if (resolved) {
      return { uri: fsPathToUri(resolved), range: { start: { line: 0, character: 0 }, end: { line: 0, character: 0 } } };
    }
  }

  const word = wordAt(doc, position);
  if (!word) return null;
  const before = text.slice(0, word.start);
  const member = /(\$[A-Za-z_]\w*|[A-Za-z_]\w*)\s*(\?->|->|::)\s*$/.exec(before);
  const merged = mergedSymbolsFor(doc);
  let owner = "";
  if (member) {
    if (member[2] === "::") {
      owner = member[1].replace(/^\$/, "");
      if (owner === "self" || owner === "static") owner = (enclosingClass(merged, word.start) || {}).name || owner;
    } else if (member[1] === "$this") {
      owner = (enclosingClass(merged, word.start) || {}).name || "";
    } else if (member[1][0] === "$") {
      owner = variableType(merged, text, member[1].slice(1), word.start);
    }
  }

  /* Check open documents first */
  for (const candidateDoc of docs.values()) {
    for (const symbol of flatSymbolsFor(candidateDoc)) {
      if (symbol.name !== word.name) continue;
      if (owner && symbol.owner !== owner && symbol.kind !== SymbolKind.Class) continue;
      return { uri: candidateDoc.uri, range: rangeAt(candidateDoc, symbol.nameOffset, symbol.name.length) };
    }
  }

  /* Check imported files (including inheritance chain!) */
  if (owner) {
    const found = findClassInChain(merged, owner, word.name);
    if (found && found.owner._uri && found.owner._text) {
      return { uri: found.owner._uri, range: rangeInText(found.owner._text, found.member.nameOffset, found.member.name.length) };
    }
  }
  for (const fn of merged.functions) {
    if (fn.name === word.name && fn._uri && fn._text) {
      return { uri: fn._uri, range: rangeInText(fn._text, fn.nameOffset, fn.name.length) };
    }
  }
  for (const cls of merged.classes) {
    if (cls.name === word.name && cls._uri && cls._text) {
      return { uri: cls._uri, range: rangeInText(cls._text, cls.nameOffset, cls.name.length) };
    }
  }

  const external = await sendClientRequest("holyphp/findDefinition", { name: word.name, owner });
  return external && external.length ? external : null;
}

async function handleReferences({ textDocument, position, context }) {
  const doc = docs.get(textDocument.uri);
  if (!doc) return [];
  const word = wordAt(doc, position);
  if (!word) return [];
  const found = [];
  for (const candidateDoc of docs.values()) {
    const text = candidateDoc.getText();
    const code = stripNonCode(text);
    const re = new RegExp(`\\b${word.name}\\b`, "g");
    let m;
    while ((m = re.exec(code))) {
      if (context && !context.includeDeclaration) {
        const declared = flatSymbolsFor(candidateDoc).some((s) => s.name === word.name && s.nameOffset === m.index);
        if (declared) continue;
      }
      found.push({ uri: candidateDoc.uri, range: rangeAt(candidateDoc, m.index, word.name.length) });
    }
  }
  const openUris = [...docs.keys()];
  const external = await sendClientRequest("holyphp/findReferences", { name: word.name, excludeUris: openUris });
  return found.concat(external || []);
}

async function handlePrepareRename({ textDocument, position }) {
  const doc = docs.get(textDocument.uri);
  if (!doc) return null;
  const word = wordAt(doc, position);
  if (!word || data.builtin(word.name)) return null;
  const declared = [...docs.values()].some((candidateDoc) =>
    flatSymbolsFor(candidateDoc).some((symbol) => symbol.name === word.name) ||
    candidateDoc.symbols().variables.some((v) => v.name === word.name)
  );
  if (!declared) {
    const external = await sendClientRequest("holyphp/findDefinition", { name: word.name, owner: "" });
    if (!external || !external.length) return null;
  }
  return { range: rangeAt(doc, word.start, word.name.length), placeholder: word.name };
}

async function handleRename({ textDocument, position, newName }) {
  if (!/^[A-Za-z_]\w*$/.test(newName || "")) return null;
  const doc = docs.get(textDocument.uri);
  if (!doc) return null;
  const word = wordAt(doc, position);
  if (!word || data.builtin(word.name)) return null;
  const changes = {};
  for (const candidateDoc of docs.values()) {
    const text = candidateDoc.getText();
    const code = stripNonCode(text);
    const re = new RegExp(`\\b${word.name}\\b`, "g");
    const edits = [];
    let m;
    while ((m = re.exec(code))) edits.push({ range: rangeAt(candidateDoc, m.index, word.name.length), newText: newName });
    if (edits.length) changes[candidateDoc.uri] = edits;
  }
  const external = await sendClientRequest("holyphp/rename", { name: word.name, newName, excludeUris: [...docs.keys()] });
  Object.assign(changes, external || {});
  return { changes };
}

function handleInlayHint({ textDocument, range }) {
  const doc = docs.get(textDocument.uri);
  if (!doc) return [];
  const text = doc.getText();
  const code = stripNonCode(text);
  const hints = [];
  const re = /\blet\s+(?:mut\s+)?(\$[A-Za-z_]\w*)\s*=\s*new\s+([A-Za-z_]\w*)/g;
  let m;
  while ((m = re.exec(code))) {
    const varEnd = m.index + m[0].indexOf(m[1]) + m[1].length;
    const pos = doc.positionAt(varEnd);
    if (range && (pos.line < range.start.line || pos.line > range.end.line)) continue;
    hints.push({ position: pos, label: `: ${m[2]}`, kind: 1 });
  }
  return hints;
}

/* ---------------- message dispatcher ---------------- */

async function dispatch(msg) {
  /* Response to a server->client request */
  if (msg.id !== undefined && !msg.method) {
    const entry = pendingClientRequests.get(msg.id);
    if (entry) {
      pendingClientRequests.delete(msg.id);
      clearTimeout(entry.timer);
      entry.resolve(msg.error ? null : msg.result);
    }
    return;
  }

  const { method, id, params } = msg;
  const p = params || {};

  if (method === "exit") {
    process.exit(shutdownRequested ? 0 : 0);
  }
  if (method === "shutdown") {
    shutdownRequested = true;
    if (id !== undefined) sendResult(id, null);
    return;
  }
  if (method === "initialized" || method === "$/cancelRequest" || method === "$/setTrace") return;

  if (method === "textDocument/didOpen") {
    const td = p.textDocument;
    if (td && td.uri) docs.set(td.uri, new Doc(td.uri, td.text || "", td.version || 1));
    return;
  }
  if (method === "textDocument/didChange") {
    const td = p.textDocument;
    const doc = td && docs.get(td.uri);
    if (doc) {
      doc.applyChanges(p.contentChanges);
      if (td.version !== undefined) doc.version = td.version;
    }
    return;
  }
  if (method === "textDocument/didClose") {
    const td = p.textDocument;
    if (td && td.uri) docs.delete(td.uri);
    return;
  }
  if (method === "textDocument/didSave") {
    diskCache.clear();
    return;
  }

  if (id === undefined) return;

  try {
    switch (method) {
      case "initialize": return sendResult(id, handleInitialize(p));
      case "textDocument/completion": return sendResult(id, await handleCompletion(p));
      case "textDocument/hover": return sendResult(id, handleHover(p));
      case "textDocument/signatureHelp": return sendResult(id, handleSignatureHelp(p));
      case "textDocument/documentSymbol": return sendResult(id, handleDocumentSymbol(p));
      case "workspace/symbol": return sendResult(id, await handleWorkspaceSymbol(p));
      case "textDocument/definition": return sendResult(id, await handleDefinition(p));
      case "textDocument/references": return sendResult(id, await handleReferences(p));
      case "textDocument/prepareRename": return sendResult(id, await handlePrepareRename(p));
      case "textDocument/rename": return sendResult(id, await handleRename(p));
      case "textDocument/codeAction": return sendResult(id, handleCodeAction(p));
      case "textDocument/formatting": return sendResult(id, handleDocumentFormatting(p));
      case "textDocument/inlayHint": return sendResult(id, handleInlayHint(p));
      default: return sendError(id, -32601, `Method not found: ${method}`);
    }
  } catch (err) {
    sendError(id, -32603, err && err.message ? err.message : String(err));
  }
}

/* ---------------- stdin reader loop ---------------- */

let rxBuffer = Buffer.alloc(0);

function pumpBuffer() {
  while (true) {
    const headerEnd = rxBuffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) return;
    const header = rxBuffer.subarray(0, headerEnd).toString("ascii");
    const match = /Content-Length:\s*(\d+)/i.exec(header);
    if (!match) {
      rxBuffer = rxBuffer.subarray(headerEnd + 4);
      continue;
    }
    const len = parseInt(match[1], 10);
    const total = headerEnd + 4 + len;
    if (rxBuffer.length < total) return;
    const body = rxBuffer.subarray(headerEnd + 4, total).toString("utf8");
    rxBuffer = rxBuffer.subarray(total);
    let msg;
    try {
      msg = JSON.parse(body);
    } catch (_) {
      continue;
    }
    dispatch(msg);
  }
}

if (require.main === module) {
  process.stdin.on("data", (chunk) => {
    rxBuffer = Buffer.concat([rxBuffer, chunk]);
    pumpBuffer();
  });
  process.stdin.on("end", () => process.exit(0));
}

module.exports = { handleInitialize, handleHover, handleCompletion, handleDocumentSymbol, handleSignatureHelp };
