/* Saving one .hphp file re-checks the other open HolyPHP documents, whose
 * diagnostics depend on it through imports (no "Reload Window" needed). */
"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const path = require("node:path");
const mock = require("./mock-vscode");

mock.install();
const ext = require(path.join(__dirname, "..", "extension.js"));

test("saving an imported file re-checks the other open documents", () => {
  const scheduled = [];
  const orig = ext._internals.Checker.prototype.schedule;
  ext._internals.Checker.prototype.schedule = function (doc, immediate) { scheduled.push([doc.uri.toString(), immediate]); };
  try {
    const doc = (name) => ({ languageId: "holyphp", uri: { toString: () => "file:///p/" + name, fsPath: "/p/" + name } });
    const main = doc("main.hphp"), day1 = doc("day1.hphp");
    mock.vscode.workspace.textDocuments = [main, day1];
    ext.activate({ subscriptions: [], extensionPath: path.join(__dirname, "..") });

    scheduled.length = 0;   // activation checks the open documents once
    for (const h of mock.handlers.save) h(day1);
    assert.deepEqual(scheduled.sort(), [["file:///p/day1.hphp", true], ["file:///p/main.hphp", true]]);

    scheduled.length = 0;
    for (const h of mock.handlers.watch) h({ toString: () => "file:///p/other.hphp" });
    assert.ok(scheduled.some(([u]) => u === "file:///p/main.hphp"), "disk change must re-check open documents");
  } finally {
    ext._internals.Checker.prototype.schedule = orig;
    mock.vscode.workspace.textDocuments = [];
  }
});
