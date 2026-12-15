/* test/icon-theme.test.js — Material Icon Theme discovery, non-destructive merge, and sync tests. */
"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const os = require("node:os");
const mock = require("./mock-vscode");

mock.install();
const ext = require(path.join(__dirname, "..", "extension.js"));
const iconTheme = require(path.join(__dirname, "..", "lib", "icon-theme.js"));

function mkTmpDir(prefix) {
  return fs.mkdtempSync(path.join(os.tmpdir(), prefix));
}

function createFakeMaterialExt(baseDir, folderName, version, extraIcons = {}) {
  const extDir = path.join(baseDir, folderName);
  fs.mkdirSync(path.join(extDir, "dist"), { recursive: true });
  fs.mkdirSync(path.join(extDir, "icons"), { recursive: true });
  fs.writeFileSync(
    path.join(extDir, "package.json"),
    JSON.stringify({ name: "material-icon-theme", publisher: "PKief", version }),
    "utf8"
  );
  fs.writeFileSync(path.join(extDir, "icons", "php.svg"), "<svg>php</svg>", "utf8");
  fs.writeFileSync(path.join(extDir, "icons", "folder_src.svg"), "<svg>src</svg>", "utf8");
  for (const [k, v] of Object.entries(extraIcons)) {
    fs.writeFileSync(path.join(extDir, "icons", k), v, "utf8");
  }
  const manifest = {
    hidesExplorerArrows: true,
    iconDefinitions: {
      _f_php: { iconPath: "./../icons/php.svg" },
      _f_folder_src: { iconPath: "./../icons/folder_src.svg" },
    },
    fileExtensions: { php: "_f_php", hphp: "_f_php" },
    fileNames: { "composer.json": "_f_php" },
    folderNames: { src: "_f_folder_src" },
    folderNamesExpanded: { src: "_f_folder_src" },
    languageIds: { php: "_f_php" },
    light: { fileExtensions: { php: "_f_php" }, languageIds: { php: "_f_php" } },
    highContrast: { fileExtensions: { php: "_f_php" } },
  };
  const manifestRaw = JSON.stringify(manifest, null, 2);
  fs.writeFileSync(path.join(extDir, "dist", "material-icons.json"), manifestRaw, "utf8");
  return { extDir, manifestRaw };
}

test("mergeMaterialIconTheme preserves Material icons and maps .hphp & holyphp", () => {
  const input = {
    iconDefinitions: {
      _f_php: { iconPath: "./material-icons/php.svg" },
      _f_ts: { iconPath: "./material-icons/ts.svg" },
    },
    fileExtensions: { php: "_f_php", ts: "_f_ts" },
    folderNames: { src: "_f_folder_src" },
    languageIds: { php: "_f_php" },
    light: { fileExtensions: { php: "_f_php" }, languageIds: { php: "_f_php" } },
  };
  const merged = iconTheme.mergeMaterialIconTheme(input);

  assert.equal(input.fileExtensions.hphp, undefined, "input manifest must not be mutated");
  assert.deepEqual(merged.iconDefinitions.holyphp, { iconPath: "./hphp-file.png" });
  assert.equal(merged.iconDefinitions._f_ts.iconPath, "./material-icons/ts.svg");
  assert.equal(merged.fileExtensions.php, "_f_php");
  assert.equal(merged.fileExtensions.hphp, "holyphp");
  assert.equal(merged.languageIds.holyphp, "holyphp");
  assert.equal(merged.folderNames.src, "_f_folder_src");
  assert.equal(merged.light.fileExtensions.hphp, "holyphp");
  assert.equal(merged.light.languageIds.holyphp, "holyphp");
});

test("findMaterialIconThemeExtension ignores .obsolete and picks highest version", () => {
  const root = mkTmpDir("hphp-ext-find-");
  try {
    const extRoot = path.join(root, ".vscode", "extensions");
    createFakeMaterialExt(extRoot, "pkief.material-icon-theme-5.10.0", "5.10.0");
    createFakeMaterialExt(extRoot, "pkief.material-icon-theme-5.14.0", "5.14.0");
    createFakeMaterialExt(extRoot, "pkief.material-icon-theme-9.9.9", "9.9.9");
    fs.writeFileSync(
      path.join(extRoot, ".obsolete"),
      JSON.stringify({ "pkief.material-icon-theme-9.9.9": true }),
      "utf8"
    );

    const found = iconTheme.findMaterialIconThemeExtension({ searchDirs: [extRoot] });
    assert.ok(found);
    assert.equal(found.version, "5.14.0");
    assert.ok(found.manifestPath.endsWith(path.join("dist", "material-icons.json")));
  } finally {
    fs.rmSync(root, { recursive: true, force: true });
  }
});

test("syncMaterialIconTheme copies assets read-only, caches, and resyncs on version upgrade", () => {
  const root = mkTmpDir("hphp-sync-");
  try {
    const searchDir = path.join(root, "vscode-ext");
    const { extDir, manifestRaw } = createFakeMaterialExt(searchDir, "pkief.material-icon-theme-5.12.0", "5.12.0");

    const ourExt = path.join(root, "holyphp-ext");
    fs.mkdirSync(path.join(ourExt, "icons"), { recursive: true });
    fs.writeFileSync(path.join(ourExt, "icons", "hphp-file.png"), "PNG", "utf8");

    const res1 = iconTheme.syncMaterialIconTheme({ extensionPath: ourExt, searchDirs: [searchDir] });
    assert.equal(res1.synced, true);
    assert.equal(res1.upToDate, false);
    assert.equal(res1.version, "5.12.0");

    // Material Icon Theme's original manifest must remain completely untouched
    assert.equal(fs.readFileSync(path.join(extDir, "dist", "material-icons.json"), "utf8"), manifestRaw);

    const outTheme = JSON.parse(fs.readFileSync(res1.themePath, "utf8"));
    assert.equal(outTheme.iconDefinitions._f_php.iconPath, "./material-icons/php.svg");
    assert.equal(outTheme.iconDefinitions.holyphp.iconPath, "./hphp-file.png");
    assert.equal(outTheme.fileExtensions.hphp, "holyphp");
    assert.equal(outTheme.languageIds.holyphp, "holyphp");
    assert.ok(fs.existsSync(path.join(ourExt, "icons", "material-icons", "php.svg")));

    // Second call with same version hits cache
    const res2 = iconTheme.syncMaterialIconTheme({ extensionPath: ourExt, searchDirs: [searchDir] });
    assert.equal(res2.synced, true);
    assert.equal(res2.upToDate, true);

    // Upgrade Material Icon Theme -> auto-resyncs
    createFakeMaterialExt(searchDir, "pkief.material-icon-theme-5.15.0", "5.15.0", { "new.svg": "<svg>new</svg>" });
    const res3 = iconTheme.syncMaterialIconTheme({ extensionPath: ourExt, searchDirs: [searchDir] });
    assert.equal(res3.synced, true);
    assert.equal(res3.upToDate, false);
    assert.equal(res3.version, "5.15.0");
  } finally {
    fs.rmSync(root, { recursive: true, force: true });
  }
});

test("holyphp.enableMaterialIconTheme switches workbench.iconTheme when Material Icon Theme is present", async () => {
  const root = mkTmpDir("hphp-cmd-sync-");
  const prevGetExt = mock.vscode.extensions.getExtension;
  const prevGetCfg = mock.vscode.workspace.getConfiguration;
  const prevInfo = mock.vscode.window.showInformationMessage;
  const prevLen = mock.commands.length;

  try {
    const matDir = path.join(root, "mat");
    createFakeMaterialExt(matDir, "pkief.material-icon-theme-5.16.0", "5.16.0");
    const matExtPath = path.join(matDir, "pkief.material-icon-theme-5.16.0");

    const ourExt = path.join(root, "our-ext");
    fs.mkdirSync(path.join(ourExt, "icons"), { recursive: true });
    fs.writeFileSync(path.join(ourExt, "icons", "hphp-file.png"), "PNG", "utf8");

    let activeIconTheme = "material-icon-theme";
    const infoMessages = [];
    mock.vscode.extensions.getExtension = (id) =>
      id === iconTheme.MATERIAL_EXT_ID
        ? { extensionPath: matExtPath, packageJSON: { version: "5.16.0" } }
        : undefined;
    mock.vscode.workspace.getConfiguration = (section) => ({
      get: (key, def) => (section === "workbench" && key === "iconTheme" ? activeIconTheme : def),
      async update(key, value) {
        if (section === "workbench" && key === "iconTheme") activeIconTheme = value;
      },
    });
    mock.vscode.window.showInformationMessage = async (msg) => {
      infoMessages.push(msg);
      return "Not now";
    };

    const stateMap = new Map();
    const ctx = {
      subscriptions: [],
      extensionPath: ourExt,
      globalState: {
        get: (k, d) => (stateMap.has(k) ? stateMap.get(k) : d),
        update: async (k, v) => stateMap.set(k, v),
      },
    };
    ext.activate(ctx);
    const enableCmd = mock.commands.slice(prevLen).find((c) => c.id === "holyphp.enableMaterialIconTheme");
    assert.ok(enableCmd, "holyphp.enableMaterialIconTheme command not registered");

    await enableCmd.fn();
    assert.equal(activeIconTheme, iconTheme.HOLYPHP_THEME_ID);
    assert.ok(fs.existsSync(path.join(ourExt, "icons", "material-holyphp-icon-theme.json")));
    assert.ok(infoMessages.some((m) => m.includes("5.16.0")));
  } finally {
    mock.commands.length = prevLen;
    mock.vscode.extensions.getExtension = prevGetExt;
    mock.vscode.workspace.getConfiguration = prevGetCfg;
    mock.vscode.window.showInformationMessage = prevInfo;
    fs.rmSync(root, { recursive: true, force: true });
  }
});
