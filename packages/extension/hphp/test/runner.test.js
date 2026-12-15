/* test/runner.test.js — Shell-aware terminal quoting and HolyPHP project entry resolution. */
"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const os = require("node:os");
const mock = require("./mock-vscode");

mock.install();
const ext = require(path.join(__dirname, "..", "extension.js"));
const runner = require(path.join(__dirname, "..", "lib", "runner.js"));

function mkTmpDir(prefix) {
  return fs.mkdtempSync(path.join(os.tmpdir(), prefix));
}

test("detectShellKind distinguishes PowerShell, cmd, and POSIX shells", () => {
  assert.equal(runner.detectShellKind("C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe"), "powershell");
  assert.equal(runner.detectShellKind("C:\\Program Files\\PowerShell\\7\\pwsh.exe"), "powershell");
  assert.equal(runner.detectShellKind("pwsh"), "powershell");
  assert.equal(runner.detectShellKind("C:\\Windows\\System32\\cmd.exe"), "cmd");
  assert.equal(runner.detectShellKind("C:\\Program Files\\Git\\bin\\bash.exe"), "posix");
  assert.equal(runner.detectShellKind("/bin/zsh"), "posix");
});

test("buildRunCommand leaves whitespace-free compiler unquoted in PowerShell and uses & when quoted", () => {
  const plain = runner.buildRunCommand({
    compilerPath: "hphp",
    filePath: "C:\\work\\hello.hphp",
    shellKind: "powershell",
  });
  assert.equal(plain, "hphp run C:\\work\\hello.hphp");

  const withSpaces = runner.buildRunCommand({
    compilerPath: "C:\\Program Files\\HolyPHP\\hphp.exe",
    filePath: "C:\\My Projects\\hello world.hphp",
    shellKind: "powershell",
  });
  assert.equal(
    withSpaces,
    '& "C:\\Program Files\\HolyPHP\\hphp.exe" run "C:\\My Projects\\hello world.hphp"'
  );

  const posix = runner.buildRunCommand({
    compilerPath: "/opt/holy php/hphp",
    filePath: "/home/user/my app/main.hphp",
    projectRoot: "/home/user/my app",
    shellKind: "posix",
  });
  assert.equal(posix, "cd '/home/user/my app' && '/opt/holy php/hphp' run main.hphp");

  const cmdExe = runner.buildRunCommand({
    compilerPath: "C:\\Tools\\Holy PHP\\hphp.exe",
    filePath: "D:\\App Folder\\src\\main.hphp",
    projectRoot: "D:\\App Folder",
    shellKind: "cmd",
  });
  assert.equal(cmdExe, 'cd /d "D:\\App Folder" && "C:\\Tools\\Holy PHP\\hphp.exe" run src/main.hphp');
});

test("findHolyPhpProject detects hphp.yaml and hphp.json up to workspace root", () => {
  const tmp = mkTmpDir("hphp-proj-");
  try {
    const wsRoot = path.join(tmp, "workspace");
    const projRoot = path.join(wsRoot, "myapp");
    const nestedDir = path.join(projRoot, "src", "routes");
    fs.mkdirSync(nestedDir, { recursive: true });
    fs.writeFileSync(
      path.join(projRoot, "hphp.yaml"),
      '# HolyPHP project\nname: myapp\nentry: src/main.hphp # default\n',
      "utf8"
    );
    const entryFile = path.join(projRoot, "src", "main.hphp");
    const nestedFile = path.join(nestedDir, "users.hphp");
    fs.writeFileSync(entryFile, "<?hphp\necho 1;\n", "utf8");
    fs.writeFileSync(nestedFile, "<?hphp\necho 2;\n", "utf8");

    const detected = runner.findHolyPhpProject(nestedFile, wsRoot);
    assert.ok(detected);
    assert.equal(path.resolve(detected.root), path.resolve(projRoot));
    assert.equal(path.resolve(detected.entry), path.resolve(entryFile));

    // hphp.json fallback
    const legacyRoot = path.join(wsRoot, "legacy");
    fs.mkdirSync(path.join(legacyRoot, "app"), { recursive: true });
    const legacyEntry = path.join(legacyRoot, "app", "boot.hphp");
    fs.writeFileSync(path.join(legacyRoot, "hphp.json"), JSON.stringify({ name: "legacy", entry: "app/boot.hphp" }), "utf8");
    fs.writeFileSync(legacyEntry, "<?hphp\n", "utf8");
    const legacy = runner.findHolyPhpProject(legacyEntry, wsRoot);
    assert.ok(legacy);
    assert.equal(path.resolve(legacy.entry), path.resolve(legacyEntry));

    // Does not escape above workspaceRoot
    const outsideProj = path.join(tmp, "hphp.yaml");
    fs.writeFileSync(outsideProj, "entry: src/main.hphp\n", "utf8");
    fs.mkdirSync(path.join(tmp, "src"), { recursive: true });
    fs.writeFileSync(path.join(tmp, "src", "main.hphp"), "<?hphp\n", "utf8");
    const standaloneDir = path.join(wsRoot, "standalone");
    fs.mkdirSync(standaloneDir, { recursive: true });
    const standaloneFile = path.join(standaloneDir, "one.hphp");
    fs.writeFileSync(standaloneFile, "<?hphp\n", "utf8");
    assert.equal(runner.findHolyPhpProject(standaloneFile, wsRoot), null);
  } finally {
    fs.rmSync(tmp, { recursive: true, force: true });
  }
});

test("holyphp.run runs project entrypoint and holyphp.runFile runs active file only", async () => {
  const tmp = mkTmpDir("hphp-run-cmd-");
  const prevLen = mock.commands.length;
  const prevEditor = mock.vscode.window.activeTextEditor;
  const prevGetCfg = mock.vscode.workspace.getConfiguration;
  const prevDocs = mock.vscode.workspace.textDocuments;
  const prevFolders = mock.vscode.workspace.workspaceFolders;
  const prevShell = mock.vscode.env.shell;

  try {
    const projRoot = path.join(tmp, "demo app");
    fs.mkdirSync(path.join(projRoot, "src"), { recursive: true });
    const mainFile = path.join(projRoot, "src", "main.hphp");
    const routeFile = path.join(projRoot, "src", "routes.hphp");
    fs.writeFileSync(path.join(projRoot, "hphp.yaml"), "name: demo\nentry: src/main.hphp\n", "utf8");
    fs.writeFileSync(mainFile, "<?hphp\n", "utf8");
    fs.writeFileSync(routeFile, "<?hphp\n", "utf8");

    let savedMain = false;
    let savedRoute = false;
    const mainDoc = {
      languageId: "holyphp",
      uri: mock.Uri.file(mainFile),
      isDirty: true,
      async save() { savedMain = true; this.isDirty = false; return true; },
    };
    const routeDoc = {
      languageId: "holyphp",
      uri: mock.Uri.file(routeFile),
      isDirty: true,
      async save() { savedRoute = true; this.isDirty = false; return true; },
    };

    mock.vscode.workspace.workspaceFolders = [{ uri: mock.Uri.file(tmp) }];
    mock.vscode.workspace.textDocuments = [mainDoc, routeDoc];
    mock.vscode.window.activeTextEditor = { document: routeDoc };
    mock.vscode.window.terminals.length = 0;
    mock.vscode.env.shell = "C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
    mock.vscode.workspace.getConfiguration = (section) => ({
      get: (key, def) => (section === "holyphp" && key === "compilerPath" ? "hphp" : def),
    });

    const ctx = { subscriptions: [], extensionPath: path.join(__dirname, "..") };
    ext.activate(ctx);
    const registered = mock.commands.slice(prevLen);
    const runCmd = registered.find((c) => c.id === "holyphp.run");
    const runFileCmd = registered.find((c) => c.id === "holyphp.runFile");
    assert.ok(runCmd && runFileCmd);

    await runCmd.fn();
    assert.equal(savedMain, true, "dirty project entry must be saved");
    assert.equal(savedRoute, true, "dirty active file must be saved");
    const term = mock.vscode.window.terminals.find((t) => t.name === "HolyPHP");
    assert.ok(term);
    assert.equal(term.commands[0], `cd "${projRoot}"; hphp run src/main.hphp`);

    await runFileCmd.fn();
    assert.equal(term.commands[1], `hphp run "${routeFile}"`);
  } finally {
    mock.commands.length = prevLen;
    mock.vscode.window.activeTextEditor = prevEditor;
    mock.vscode.workspace.getConfiguration = prevGetCfg;
    mock.vscode.workspace.textDocuments = prevDocs;
    mock.vscode.workspace.workspaceFolders = prevFolders;
    mock.vscode.env.shell = prevShell;
    fs.rmSync(tmp, { recursive: true, force: true });
  }
});
