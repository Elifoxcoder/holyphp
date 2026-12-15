/* lib/icon-theme.js — Non-destructive Material Icon Theme discovery, asset sync, and merge.
 *
 * Reads `PKief.material-icon-theme`'s `dist/material-icons.json` strictly READ-ONLY,
 * copies referenced icon assets into our extension's `icons/material-icons/` cache,
 * merges HolyPHP's custom halo icon (`./hphp-file.png`) for `.hphp` and `holyphp`,
 * and writes `./icons/material-holyphp-icon-theme.json`.
 */
"use strict";

const fs = require("fs");
const path = require("path");
const os = require("os");

const MATERIAL_EXT_ID = "PKief.material-icon-theme";
const HOLYPHP_THEME_ID = "material-icon-theme-holyphp";
const SYNC_STATE_FILE = ".material-sync-state.json";
const DEFAULT_THEME_REL = "./icons/material-holyphp-icon-theme.json";
const DEFAULT_ICON_REL = "./hphp-file.png";

function compareSemverDesc(a, b) {
  const pa = String(a || "0.0.0").split(/[^0-9]+/).map((n) => parseInt(n, 10) || 0);
  const pb = String(b || "0.0.0").split(/[^0-9]+/).map((n) => parseInt(n, 10) || 0);
  const len = Math.max(pa.length, pb.length);
  for (let i = 0; i < len; i++) {
    const diff = (pb[i] || 0) - (pa[i] || 0);
    if (diff !== 0) return diff;
  }
  return 0;
}

function defaultExtensionSearchDirs(homeDir = os.homedir()) {
  if (!homeDir) return [];
  return [
    path.join(homeDir, ".vscode", "extensions"),
    path.join(homeDir, ".antigravity", "extensions"),
    path.join(homeDir, ".vscode-insiders", "extensions"),
    path.join(homeDir, ".cursor", "extensions"),
  ];
}

function readJsonSafe(filePath) {
  try {
    return JSON.parse(fs.readFileSync(filePath, "utf8"));
  } catch (_) {
    return null;
  }
}

function resolveMaterialManifestPath(extPath) {
  if (!extPath) return null;
  const distManifest = path.join(extPath, "dist", "material-icons.json");
  if (fs.existsSync(distManifest)) return distManifest;

  const pkg = readJsonSafe(path.join(extPath, "package.json"));
  const themes = pkg && pkg.contributes && Array.isArray(pkg.contributes.iconThemes)
    ? pkg.contributes.iconThemes
    : [];
  for (const theme of themes) {
    if (!theme || typeof theme.path !== "string") continue;
    const candidate = path.resolve(extPath, theme.path);
    if (fs.existsSync(candidate)) return candidate;
  }
  return null;
}

function isInsideDir(parentDir, childPath) {
  const rel = path.relative(path.resolve(parentDir), path.resolve(childPath));
  return rel !== "" && !rel.startsWith("..") && !path.isAbsolute(rel);
}

/**
 * Locate the locally installed `PKief.material-icon-theme` extension (read-only).
 * Checks `vscode.extensions.getExtension` first, then standard extension directories.
 */
function findMaterialIconThemeExtension(options = {}) {
  const vscodeApi = options.vscode;
  const homeDir = options.homeDir || os.homedir();
  const searchDirs = options.searchDirs || defaultExtensionSearchDirs(homeDir);

  if (vscodeApi && vscodeApi.extensions && typeof vscodeApi.extensions.getExtension === "function") {
    const activeExt = vscodeApi.extensions.getExtension(MATERIAL_EXT_ID);
    if (activeExt && activeExt.extensionPath) {
      const manifestPath = resolveMaterialManifestPath(activeExt.extensionPath);
      if (manifestPath) {
        const pkg = activeExt.packageJSON || readJsonSafe(path.join(activeExt.extensionPath, "package.json")) || {};
        return {
          extensionPath: activeExt.extensionPath,
          version: String(pkg.version || "0.0.0"),
          manifestPath,
          source: "vscode.extensions",
        };
      }
    }
  }

  const candidates = [];
  for (const dir of searchDirs) {
    if (!dir || !fs.existsSync(dir)) continue;
    const obsolete = readJsonSafe(path.join(dir, ".obsolete")) || {};
    let entries = [];
    try {
      entries = fs.readdirSync(dir, { withFileTypes: true });
    } catch (_) {
      continue;
    }
    for (const ent of entries) {
      if (!ent.isDirectory()) continue;
      if (obsolete[ent.name]) continue;
      const extPath = path.join(dir, ent.name);
      const nameLower = ent.name.toLowerCase();
      let pkg = null;
      if (!nameLower.startsWith("pkief.material-icon-theme")) {
        pkg = readJsonSafe(path.join(extPath, "package.json"));
        const id = pkg && pkg.publisher && pkg.name ? `${pkg.publisher}.${pkg.name}`.toLowerCase() : "";
        if (id !== MATERIAL_EXT_ID.toLowerCase()) continue;
      } else {
        pkg = readJsonSafe(path.join(extPath, "package.json"));
      }
      const manifestPath = resolveMaterialManifestPath(extPath);
      if (!manifestPath) continue;
      const fallbackVer = (ent.name.match(/-(\d+\.\d+\.\d+.*)$/) || [])[1] || "0.0.0";
      candidates.push({
        extensionPath: extPath,
        version: String((pkg && pkg.version) || fallbackVer),
        manifestPath,
        source: dir,
      });
    }
  }

  if (candidates.length === 0) return null;
  candidates.sort((a, b) => compareSemverDesc(a.version, b.version));
  return candidates[0];
}

function buildDefaultHolyPhpTheme(iconAssetRelPath = DEFAULT_ICON_REL, languageId = "holyphp") {
  return {
    hidesExplorerArrows: false,
    iconDefinitions: {
      holyphp: { iconPath: iconAssetRelPath },
    },
    fileExtensions: {
      hphp: "holyphp",
    },
    languageIds: {
      [languageId]: "holyphp",
    },
  };
}

/**
 * Pure merge of a Material Icon Theme manifest object with HolyPHP's custom icon.
 */
function mergeMaterialIconTheme(materialManifest, options = {}) {
  const iconAssetRelPath = options.iconAssetRelPath || DEFAULT_ICON_REL;
  const languageId = options.languageId || "holyphp";
  const base = materialManifest && typeof materialManifest === "object"
    ? JSON.parse(JSON.stringify(materialManifest))
    : buildDefaultHolyPhpTheme(iconAssetRelPath, languageId);

  if (!base.iconDefinitions || typeof base.iconDefinitions !== "object") {
    base.iconDefinitions = {};
  }
  base.iconDefinitions.holyphp = { iconPath: iconAssetRelPath };

  if (!base.fileExtensions || typeof base.fileExtensions !== "object") {
    base.fileExtensions = {};
  }
  base.fileExtensions.hphp = "holyphp";

  if (!base.languageIds || typeof base.languageIds !== "object") {
    base.languageIds = {};
  }
  base.languageIds[languageId] = "holyphp";

  for (const section of ["light", "highContrast"]) {
    const sub = base[section];
    if (!sub || typeof sub !== "object") continue;
    if (sub.fileExtensions && typeof sub.fileExtensions === "object") {
      sub.fileExtensions.hphp = "holyphp";
    }
    if (sub.languageIds && typeof sub.languageIds === "object") {
      sub.languageIds[languageId] = "holyphp";
    }
  }

  return base;
}

function copyMaterialAssetsAndRewritePaths(manifest, manifestPath, materialExtPath, ourIconsDir) {
  const manifestDir = path.dirname(manifestPath);
  const materialIconsRoot = path.join(materialExtPath, "icons");
  const cacheIconsDir = path.join(ourIconsDir, "material-icons");
  const cacheFontsDir = path.join(ourIconsDir, "material-fonts");

  if (manifest.iconDefinitions && typeof manifest.iconDefinitions === "object") {
    for (const def of Object.values(manifest.iconDefinitions)) {
      if (!def || typeof def.iconPath !== "string" || !def.iconPath.trim()) continue;
      const srcAsset = path.resolve(manifestDir, def.iconPath);
      if (!isInsideDir(materialExtPath, srcAsset) || !fs.existsSync(srcAsset)) continue;

      const relFromIcons = isInsideDir(materialIconsRoot, srcAsset)
        ? path.relative(materialIconsRoot, srcAsset)
        : path.basename(srcAsset);
      const destAsset = path.join(cacheIconsDir, relFromIcons);
      fs.mkdirSync(path.dirname(destAsset), { recursive: true });
      fs.copyFileSync(srcAsset, destAsset);
      def.iconPath = "./material-icons/" + relFromIcons.split(path.sep).join("/");
    }
  }

  if (Array.isArray(manifest.fonts)) {
    for (const font of manifest.fonts) {
      if (!font || !Array.isArray(font.src)) continue;
      for (const srcItem of font.src) {
        if (!srcItem || typeof srcItem.path !== "string") continue;
        const srcFont = path.resolve(manifestDir, srcItem.path);
        if (!isInsideDir(materialExtPath, srcFont) || !fs.existsSync(srcFont)) continue;
        const relFont = path.basename(srcFont);
        const destFont = path.join(cacheFontsDir, relFont);
        fs.mkdirSync(path.dirname(destFont), { recursive: true });
        fs.copyFileSync(srcFont, destFont);
        srcItem.path = "./material-fonts/" + relFont;
      }
    }
  }

  return manifest;
}

function readSyncState(ourIconsDir) {
  return readJsonSafe(path.join(ourIconsDir, SYNC_STATE_FILE));
}

function writeDefaultThemeIfNeeded(ourIconsDir) {
  const themePath = path.join(ourIconsDir, "material-holyphp-icon-theme.json");
  if (!fs.existsSync(themePath)) {
    fs.mkdirSync(ourIconsDir, { recursive: true });
    fs.writeFileSync(themePath, JSON.stringify(buildDefaultHolyPhpTheme(), null, 2) + "\n", "utf8");
  }
  return themePath;
}

/**
 * Sync Material Icon Theme (read-only) into our extension's `icons/` directory
 * and write `icons/material-holyphp-icon-theme.json`.
 */
function syncMaterialIconTheme(options = {}) {
  const extensionPath = options.extensionPath;
  if (!extensionPath) {
    throw new Error("extensionPath is required");
  }
  const ourIconsDir = path.join(extensionPath, "icons");
  const themePath = path.join(ourIconsDir, "material-holyphp-icon-theme.json");
  const statePath = path.join(ourIconsDir, SYNC_STATE_FILE);

  const found = findMaterialIconThemeExtension(options);
  if (!found) {
    writeDefaultThemeIfNeeded(ourIconsDir);
    return {
      synced: false,
      reason: "material-not-installed",
      themePath,
    };
  }

  const prevState = readSyncState(ourIconsDir);
  if (
    !options.force &&
    prevState &&
    prevState.version === found.version &&
    prevState.sourcePath === found.extensionPath &&
    fs.existsSync(themePath) &&
    fs.existsSync(path.join(ourIconsDir, "material-icons"))
  ) {
    return {
      synced: true,
      upToDate: true,
      version: found.version,
      sourcePath: found.extensionPath,
      themePath,
    };
  }

  const rawManifest = readJsonSafe(found.manifestPath);
  if (!rawManifest || typeof rawManifest !== "object") {
    writeDefaultThemeIfNeeded(ourIconsDir);
    return {
      synced: false,
      reason: "invalid-material-manifest",
      materialPath: found.manifestPath,
      themePath,
    };
  }

  fs.mkdirSync(ourIconsDir, { recursive: true });
  const cloned = JSON.parse(JSON.stringify(rawManifest));
  copyMaterialAssetsAndRewritePaths(cloned, found.manifestPath, found.extensionPath, ourIconsDir);
  const merged = mergeMaterialIconTheme(cloned, {
    iconAssetRelPath: DEFAULT_ICON_REL,
    languageId: "holyphp",
  });

  fs.writeFileSync(themePath, JSON.stringify(merged, null, 2) + "\n", "utf8");
  fs.writeFileSync(
    statePath,
    JSON.stringify(
      {
        version: found.version,
        sourcePath: found.extensionPath,
        syncedAt: new Date().toISOString(),
      },
      null,
      2
    ) + "\n",
    "utf8"
  );

  return {
    synced: true,
    upToDate: false,
    version: found.version,
    sourcePath: found.extensionPath,
    themePath,
  };
}

module.exports = {
  MATERIAL_EXT_ID,
  HOLYPHP_THEME_ID,
  SYNC_STATE_FILE,
  DEFAULT_THEME_REL,
  DEFAULT_ICON_REL,
  compareSemverDesc,
  defaultExtensionSearchDirs,
  resolveMaterialManifestPath,
  findMaterialIconThemeExtension,
  buildDefaultHolyPhpTheme,
  mergeMaterialIconTheme,
  syncMaterialIconTheme,
  readSyncState,
};
