"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const { spawn, spawnSync } = require("node:child_process");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");

function startLspProcess(cmd, args, opts = {}) {
  const server = spawn(cmd, args, { stdio: ["pipe", "pipe", "pipe"], ...opts });
  let buffer = Buffer.alloc(0);
  let sequence = 1;
  let stderrText = "";
  const pending = new Map();
  const diagnostics = new Map(); // uri -> Diagnostic[]
  const diagWaiters = [];

  server.stderr.on("data", (d) => { stderrText += d.toString("utf8"); });
  server.on("exit", (code, sig) => {
    for (const [id, entry] of pending) {
      clearTimeout(entry.timer);
      entry.reject(new Error(`LSP server exited prematurely (code=${code}, sig=${sig}): ${stderrText.trim()}`));
      pending.delete(id);
    }
  });

  server.stdout.on("data", (part) => {
    buffer = Buffer.concat([buffer, part]);
    while (true) {
      const boundary = buffer.indexOf("\r\n\r\n");
      if (boundary < 0) break;
      const header = buffer.subarray(0, boundary).toString("ascii");
      const match = /Content-Length:\s*(\d+)/i.exec(header);
      const length = match ? parseInt(match[1], 10) : 0;
      if (!length || buffer.length < boundary + 4 + length) break;
      const body = buffer.subarray(boundary + 4, boundary + 4 + length).toString("utf8");
      buffer = buffer.subarray(boundary + 4 + length);
      const message = JSON.parse(body);
      if (message.method === "textDocument/publishDiagnostics") {
        diagnostics.set(message.params.uri, message.params.diagnostics || []);
        for (let i = diagWaiters.length - 1; i >= 0; i--) {
          const w = diagWaiters[i];
          if (w.predicate(message.params.uri, message.params.diagnostics || [])) {
            clearTimeout(w.timer);
            diagWaiters.splice(i, 1);
            w.resolve(message.params.diagnostics || []);
          }
        }
      } else if (message.method && message.id !== undefined) {
        const result = message.method === "holyphp/workspaceImports" ? ["./lib/module"] : [];
        send({ jsonrpc: "2.0", id: message.id, result });
      } else if (message.id !== undefined && pending.has(message.id)) {
        const entry = pending.get(message.id);
        pending.delete(message.id);
        clearTimeout(entry.timer);
        if (message.error) entry.reject(new Error(message.error.message));
        else entry.resolve(message.result);
      }
    }
  });

  function send(message) {
    const body = Buffer.from(JSON.stringify(message), "utf8");
    server.stdin.write(Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`), body]));
  }
  function request(method, params, timeoutMs = 8000) {
    const id = sequence++;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        pending.delete(id);
        reject(new Error(`LSP request timed out: ${method} (stderr: ${stderrText.trim()})`));
      }, timeoutMs);
      pending.set(id, { resolve, reject, timer });
      send({ jsonrpc: "2.0", id, method, params });
    });
  }
  function waitForDiagnostics(uri, checkFn, timeoutMs = 5000) {
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => reject(new Error(`Timed out waiting for diagnostics on ${uri}`)), timeoutMs);
      diagWaiters.push({
        predicate: (u, diags) => u === uri && checkFn(diags),
        resolve,
        timer,
      });
    });
  }

  return {
    server,
    request,
    notify: (method, params) => send({ jsonrpc: "2.0", method, params }),
    sendRaw: (str) => server.stdin.write(str),
    diagnostics,
    waitForDiagnostics,
  };
}

function findNativeHphpLsp() {
  const candidates = [
    process.env.HPHP_LSP_BIN,
    path.resolve(__dirname, "..", "..", "..", "..", "hphp"),
    "hphp",
  ].filter(Boolean);
  for (const bin of candidates) {
    try {
      const res = spawnSync(bin, ["help", "lsp"], { encoding: "utf8", timeout: 2500, stdio: ["ignore", "pipe", "pipe"] });
      const out = String((res && res.stdout) || "") + "\n" + String((res && res.stderr) || "");
      if (res && res.status === 0 && /\bhphp\s+lsp\b/i.test(out)) return bin;
    } catch (_) { /* ignore */ }
  }
  return null;
}

/* ---------------- Fallback Node.js server.js integration tests ---------------- */

test("Fallback Node LSP provides navigation, method docs, completion, signature help, quick fixes and formatting", async (t) => {
  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), "hphp-fallback-lsp-"));
  t.after(() => fs.rmSync(tmpDir, { recursive: true, force: true }));

  const helperPath = path.join(tmpDir, "helper.hphp");
  fs.writeFileSync(helperPath, `<?hphp
class BasePerson {
    // Returns the user's unique ID.
    public function getId(): int {
        return 1;
    }
}
class Person extends BasePerson {
    public string $name;
    /**
     * Greet someone by name.
     * @param string $who Target person
     * @return string Greeting message
     */
    public function greet(string $who, int $times): string {
        return $who;
    }
}
`);

  const lsp = startLspProcess(process.execPath, [path.join(__dirname, "..", "server.js"), "--stdio"]);
  t.after(() => { if (!lsp.server.killed) lsp.server.kill(); });

  const mainPath = path.join(tmpDir, "main.hphp");
  const uri = "file://" + mainPath;
  const text = `<?hphp
import "./helper.hphp";
fn compute(int $a): int {
return $a + 1;
}
let $p: Person = new Person();
$p->greet("x", 2);
$p->getId();
strlen("x");
strl("x");
`;
  const initialized = await lsp.request("initialize", { processId: process.pid, rootUri: "file://" + tmpDir, capabilities: {}, workspaceFolders: [] });
  assert.equal(initialized.serverInfo.name, "HolyPHP Language Server");
  assert.equal(initialized.capabilities.definitionProvider, true);
  assert.equal(initialized.capabilities.referencesProvider, true);
  assert.ok(initialized.capabilities.renameProvider);
  lsp.notify("initialized", {});
  lsp.notify("textDocument/didOpen", { textDocument: { uri, languageId: "holyphp", version: 1, text } });

  // Builtin completion
  const completions = await lsp.request("textDocument/completion", { textDocument: { uri }, position: { line: 9, character: 4 } });
  assert.ok(completions.some((item) => item.label === "strlen"), "builtin completion missing");

  // Member completion after $p-> (imported class + inheritance + doc-comments!)
  const memberComp = await lsp.request("textDocument/completion", { textDocument: { uri }, position: { line: 6, character: 4 } });
  const greetItem = memberComp.find((item) => item.label === "greet");
  assert.ok(greetItem, "imported method completion missing");
  assert.match(greetItem.documentation.value, /Greet someone by name/, "method doc-comment missing in completion");
  assert.ok(memberComp.some((item) => item.label === "getId"), "inherited method missing in completion");

  // Hover on method call $p->greet (shows signature + doc-comment from imported file!)
  const hoverGreet = await lsp.request("textDocument/hover", { textDocument: { uri }, position: { line: 6, character: 6 } });
  assert.ok(hoverGreet, "method hover missing");
  assert.match(hoverGreet.contents.value, /Person::greet/);
  assert.match(hoverGreet.contents.value, /Greet someone by name/);

  // Hover on builtin strlen
  const hover = await lsp.request("textDocument/hover", { textDocument: { uri }, position: { line: 8, character: 2 } });
  assert.match(hover.contents.value, /strlen/);

  // Signature help on method call $p->greet("x", 2)
  const sigHelp = await lsp.request("textDocument/signatureHelp", { textDocument: { uri }, position: { line: 6, character: 16 } });
  assert.ok(sigHelp && sigHelp.signatures.length > 0, "method signatureHelp missing");
  assert.equal(sigHelp.activeParameter, 1);

  // Cross-file go-to-definition on $p->greet -> helper.hphp
  const definition = await lsp.request("textDocument/definition", { textDocument: { uri }, position: { line: 6, character: 6 } });
  assert.ok(definition && definition.uri.endsWith("helper.hphp"), "cross-file method definition failed");

  // Hierarchical document symbols
  const helperUri = "file://" + helperPath;
  lsp.notify("textDocument/didOpen", { textDocument: { uri: helperUri, languageId: "holyphp", version: 1, text: fs.readFileSync(helperPath, "utf8") } });
  const docSyms = await lsp.request("textDocument/documentSymbol", { textDocument: { uri: helperUri } });
  const personSym = docSyms.find((s) => s.name === "Person");
  assert.ok(personSym && Array.isArray(personSym.children), "hierarchical class children missing");
  assert.ok(personSym.children.some((c) => c.name === "greet"), "method missing from DocumentSymbol children");

  // References & rename
  const references = await lsp.request("textDocument/references", { textDocument: { uri }, position: { line: 6, character: 6 }, context: { includeDeclaration: false } });
  assert.ok(references.some((item) => item.range.start.line === 6));
  const rename = await lsp.request("textDocument/rename", { textDocument: { uri }, position: { line: 6, character: 6 }, newName: "welcome" });
  assert.ok(rename.changes[uri].some((item) => item.newText === "welcome"));

  // Workspace import completion
  const importUri = "file://" + path.join(tmpDir, "importer.hphp");
  lsp.notify("textDocument/didOpen", { textDocument: { uri: importUri, languageId: "holyphp", version: 1, text: '<?hphp\nimport "./";' } });
  const imports = await lsp.request("textDocument/completion", { textDocument: { uri: importUri }, position: { line: 1, character: 10 } });
  assert.ok(imports.some((item) => item.label === "./lib/module"), "workspace import completion missing");

  // Quick fix
  const fixes = await lsp.request("textDocument/codeAction", {
    textDocument: { uri },
    range: { start: { line: 9, character: 0 }, end: { line: 9, character: 4 } },
    context: { diagnostics: [{ message: "call to undefined function 'strl()'", range: { start: { line: 9, character: 0 }, end: { line: 9, character: 4 } }, severity: 1 }] },
  });
  assert.ok(fixes.some((action) => /strlen/.test(action.title)), "builtin typo quick fix missing");

  // Formatting
  const formatting = await lsp.request("textDocument/formatting", { textDocument: { uri }, options: { tabSize: 2, insertSpaces: true } });
  assert.ok(formatting.length);
  assert.match(formatting[0].newText, /\n  return \$a \+ 1;/);

  await lsp.request("shutdown", null);
  lsp.notify("exit");
});

/* ---------------- Native compiler-backed `hphp lsp` integration tests ---------------- */

test("Native `hphp lsp` provides real diagnostics (type + borrow), method docs, hover, completion, signatureHelp, definition, symbols, formatting, and <?hphp", async (t) => {
  const hphpBin = findNativeHphpLsp();
  if (!hphpBin) {
    t.skip("native `hphp lsp` binary not found in PATH or HPHP_LSP_BIN");
    return;
  }

  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), "hphp-native-lsp-"));
  t.after(() => fs.rmSync(tmpDir, { recursive: true, force: true }));

  const repoRoot = path.resolve(__dirname, "..", "..", "..", "..");
  const libPath = path.join(tmpDir, "models.hphp");
  fs.writeFileSync(libPath, `<?hphp
/**
 * Base record with numeric ID.
 */
class Record {
    public int $id;

    // Fetch the record identifier.
    public function getId(): int {
        return $this->id;
    }
}

/**
 * Application user account.
 */
class Account extends Record {
    public string $email;

    /**
     * Send a welcome message to the user.
     * @param string $subject Message subject
     * @param int $priority Urgency level
     * @return string Status line
     */
    public function notify(string $subject, int $priority): string {
        return $this->email . ":" . $subject;
    }

    // Construct a guest account.
    public static function guest(): Account {
        let $a: Account = new Account();
        return $a;
    }
}
`);

  const mainPath = path.join(tmpDir, "app.hphp");
  const mainText = `<?hphp
import "./models.hphp";

/**
 * Sum two integers.
 */
fn sum2(int $a, int $b): int {
return $a + $b;
}

let $acc = new Account();
$acc->notify("Hi", 1);
$acc->getId();
Account::guest();
strlen("abc");
sum2(3, 4);
`;
  fs.writeFileSync(mainPath, mainText);

  const lsp = startLspProcess(hphpBin, ["lsp"], { cwd: repoRoot });
  t.after(() => { if (!lsp.server.killed) lsp.server.kill(); });

  const uri = "file://" + mainPath;
  const init = await lsp.request("initialize", { processId: process.pid, rootUri: "file://" + tmpDir, capabilities: {} });
  assert.match(init.serverInfo.name, /HolyPHP/);
  assert.equal(init.capabilities.hoverProvider, true);
  assert.equal(init.capabilities.definitionProvider, true);
  assert.equal(init.capabilities.documentFormattingProvider, true);
  lsp.notify("initialized", {});

  // Open clean <?hphp file -> 0 diagnostics
  const cleanP = lsp.waitForDiagnostics(uri, (d) => d.length === 0);
  lsp.notify("textDocument/didOpen", { textDocument: { uri, languageId: "holyphp", version: 1, text: mainText } });
  await cleanP;

  // Hover on method call $acc->notify -> signature + doc-comment from imported models.hphp!
  const hNotify = await lsp.request("textDocument/hover", { textDocument: { uri }, position: { line: 11, character: 7 } });
  assert.ok(hNotify, "native method hover returned null");
  assert.match(hNotify.contents.value, /Account::notify/);
  assert.match(hNotify.contents.value, /Send a welcome message/);

  // Hover on inherited method $acc->getId -> Base class Record::getId + doc-comment!
  const hGetId = await lsp.request("textDocument/hover", { textDocument: { uri }, position: { line: 12, character: 7 } });
  assert.ok(hGetId, "native inherited method hover returned null");
  assert.match(hGetId.contents.value, /Record::getId/);
  assert.match(hGetId.contents.value, /Fetch the record identifier/);

  // Hover on builtin strlen -> signature + cached builtin doc!
  const hStrlen = await lsp.request("textDocument/hover", { textDocument: { uri }, position: { line: 14, character: 2 } });
  assert.ok(hStrlen, "native builtin hover returned null");
  assert.match(hStrlen.contents.value, /strlen\(/);

  // Hover on local variable $acc -> inferred type Account!
  const hAcc = await lsp.request("textDocument/hover", { textDocument: { uri }, position: { line: 11, character: 1 } });
  assert.ok(hAcc && /Account/.test(hAcc.contents.value), "local variable inferred type hover missing");

  // Completion after $acc-> (instance methods + inherited methods + fields with docs)
  const compMem = await lsp.request("textDocument/completion", { textDocument: { uri }, position: { line: 11, character: 6 } });
  const notifyItem = compMem.find((x) => x.label === "notify");
  assert.ok(notifyItem && /Send a welcome message/.test(notifyItem.documentation.value), "member completion missing doc-comment");
  assert.ok(compMem.some((x) => x.label === "getId"), "inherited method missing in -> completion");

  // Completion after Account:: (static methods)
  const compStatic = await lsp.request("textDocument/completion", { textDocument: { uri }, position: { line: 13, character: 9 } });
  assert.ok(compStatic.some((x) => x.label === "guest"), "static method missing in :: completion");

  // SignatureHelp on $acc->notify("Hi", 1)
  const sig = await lsp.request("textDocument/signatureHelp", { textDocument: { uri }, position: { line: 11, character: 20 } });
  assert.ok(sig && sig.signatures.length > 0, "native method signatureHelp missing");
  assert.equal(sig.activeParameter, 1);

  // Cross-file definition on $acc->notify -> models.hphp
  const def = await lsp.request("textDocument/definition", { textDocument: { uri }, position: { line: 11, character: 7 } });
  assert.ok(def && def.uri.endsWith("models.hphp"), "native cross-file method definition failed");

  // Hierarchical Document Symbols on models.hphp
  const libUri = "file://" + libPath;
  lsp.notify("textDocument/didOpen", { textDocument: { uri: libUri, languageId: "holyphp", version: 1, text: fs.readFileSync(libPath, "utf8") } });
  const syms = await lsp.request("textDocument/documentSymbol", { textDocument: { uri: libUri } });
  const accSym = syms.find((s) => s.name === "Account");
  assert.ok(accSym && Array.isArray(accSym.children) && accSym.children.some((c) => c.name === "notify"), "hierarchical class/method symbols missing");

  // Formatting via real fmt_source
  const fmtEdits = await lsp.request("textDocument/formatting", { textDocument: { uri }, options: { tabSize: 4, insertSpaces: true } });
  assert.ok(fmtEdits.length > 0 && fmtEdits[0].newText.includes("    return $a + $b;"), "native fmt_source formatting failed");

  // Real compiler diagnostics: type error
  const typeErrP = lsp.waitForDiagnostics(uri, (d) => d.length > 0);
  lsp.notify("textDocument/didChange", {
    textDocument: { uri, version: 2 },
    contentChanges: [{ text: '<?hphp\nlet $n: int = "wrong";\n' }],
  });
  const typeErrs = await typeErrP;
  assert.ok(typeErrs.some((d) => /string|int/i.test(d.message)), "type error diagnostic missing");

  // Real compiler diagnostics: borrow error (mutable borrow while borrowed)
  const borrowErrP = lsp.waitForDiagnostics(uri, (d) => d.length > 0);
  lsp.notify("textDocument/didChange", {
    textDocument: { uri, version: 3 },
    contentChanges: [{ text: '<?hphp\nfn bad(): void {\n    let mut $x: int = 1;\n    let $r = &$x;\n    let $m = &mut $x;\n    echo $r;\n    echo $m;\n}\n' }],
  });
  const borrowErrs = await borrowErrP;
  assert.ok(borrowErrs.some((d) => /borrow|mut/i.test(d.message)), `borrow error diagnostic missing: ${JSON.stringify(borrowErrs)}`);

  // Fixing code clears stale diagnostics completely!
  const clearP = lsp.waitForDiagnostics(uri, (d) => d.length === 0);
  lsp.notify("textDocument/didChange", {
    textDocument: { uri, version: 4 },
    contentChanges: [{ text: "<?hphp\nlet $n: int = 42;\n" }],
  });
  const cleared = await clearP;
  assert.equal(cleared.length, 0, "stale diagnostics were not cleared");

  // Malformed JSON never crashes server
  lsp.sendRaw("Content-Length: 10\r\n\r\n{bad json!");
  await lsp.request("shutdown", null);
  lsp.notify("exit");
});
