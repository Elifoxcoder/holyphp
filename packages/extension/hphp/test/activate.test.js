/* Wiring smoke test; the actual LSP protocol is covered in lsp.integration.test.js. */
"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const path = require("node:path");
const mock = require("./mock-vscode");

mock.install();
const ext = require(path.join(__dirname, "..", "extension.js"));
const { commands, clients, getStatusBar } = mock;

test("activation starts the LSP client and registers editor tools", () => {
  const ctx = { subscriptions: [], extensionPath: path.join(__dirname, "..") };
  ext.activate(ctx);
  assert.equal(clients.length, 1);
  assert.equal(clients[0].started, true);
  assert.deepEqual([...clients[0].requests.keys()].sort(), [
    "holyphp/findDefinition", "holyphp/findReferences", "holyphp/findWorkspaceSymbols", "holyphp/rename", "holyphp/workspaceImports",
  ]);
  assert.deepEqual(commands.map((c) => c.id).sort(), [
    "holyphp.build",
    "holyphp.builtins",
    "holyphp.check",
    "holyphp.createProject",
    "holyphp.doctor",
    "holyphp.enableMaterialIconTheme",
    "holyphp.format",
    "holyphp.installPackage",
    "holyphp.restartLsp",
    "holyphp.run",
    "holyphp.runFile",
    "holyphp.showAsm",
    "holyphp.showIr",
  ]);
  assert.ok(getStatusBar(), "no compiler status item");
  assert.ok(ctx.subscriptions.length >= 10);
});

test("holyphp.run saves dirty .hphp file and runs hphp run in dedicated terminal", async () => {
  const runCmd = commands.find((c) => c.id === "holyphp.run");
  assert.ok(runCmd, "holyphp.run command missing");

  let saved = false;
  const uri = mock.Uri.file(path.join(__dirname, "sample.hphp"));
  const doc = {
    languageId: "holyphp",
    uri,
    isDirty: true,
    async save() {
      saved = true;
      this.isDirty = false;
      return true;
    },
  };

  const prevEditor = mock.vscode.window.activeTextEditor;
  const prevGetCfg = mock.vscode.workspace.getConfiguration;
  mock.vscode.window.terminals.length = 0;
  mock.vscode.window.activeTextEditor = { document: doc };
  mock.vscode.workspace.getConfiguration = (section) => ({
    get: (key, def) => (section === "holyphp" && key === "compilerPath" ? "/custom/bin/hphp" : def),
  });

  try {
    await runCmd.fn();
    assert.equal(saved, true, "dirty document was not saved before running");
    const term = mock.vscode.window.terminals.find((t) => t.name === "HolyPHP");
    assert.ok(term, "HolyPHP terminal was not created");
    assert.equal(term.shown, true);
    assert.equal(term.commands.length, 1);
    assert.match(term.commands[0], /\/custom\/bin\/hphp/);
    assert.match(term.commands[0], /\brun\b/);
    assert.match(term.commands[0], /sample\.hphp/);
  } finally {
    mock.vscode.window.activeTextEditor = prevEditor;
    mock.vscode.workspace.getConfiguration = prevGetCfg;
  }
});
