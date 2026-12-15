/* lib/runner.js — Shell-aware command formatting and HolyPHP project entry discovery.
 *
 * Matches `src/hphpc/project.c`:
 *   - Looks for `hphp.yaml` (preferred) or `hphp.json` walking upward from the
 *     active `.hphp` file's directory up to the workspace root.
 *   - Resolves the project `entry` (e.g. `src/main.hphp`).
 *   - Formats terminal commands safely across PowerShell (`& "..."` when quoted,
 *     unquoted when whitespace-free), cmd.exe, and POSIX shells.
 */
"use strict";

const fs = require("fs");
const path = require("path");

function needsShellQuoting(value) {
  const s = String(value || "");
  if (!s) return true;
  return /[\s"'`$&|;<>()[\]{}*?~#]/.test(s);
}

function detectShellKind(shellPath) {
  const s = String(shellPath || "").trim();
  if (!s) {
    if (process.platform === "win32") return "powershell";
    return "posix";
  }
  const base = path.posix.basename(s.replace(/\\/g, "/")).toLowerCase();
  if (/pwsh|powershell/.test(base)) return "powershell";
  if (/^cmd(\.exe)?$/.test(base)) return "cmd";
  return "posix";
}

function quoteExecutable(exe, shellKind) {
  const s = String(exe || "");
  if (!needsShellQuoting(s)) return s;
  if (shellKind === "powershell") {
    return `& "${s.replace(/"/g, '`"')}"`;
  }
  if (shellKind === "cmd") {
    return `"${s.replace(/"/g, '\\"')}"`;
  }
  return `'${s.replace(/'/g, "'\\''")}'`;
}

function quoteArg(arg, shellKind) {
  const s = String(arg || "");
  if (!needsShellQuoting(s)) return s;
  if (shellKind === "powershell") {
    return `"${s.replace(/"/g, '`"')}"`;
  }
  if (shellKind === "cmd") {
    return `"${s.replace(/"/g, '\\"')}"`;
  }
  return `'${s.replace(/'/g, "'\\''")}'`;
}

function buildRunCommand({ compilerPath, filePath, projectRoot = "", shellKind = "posix" }) {
  const target = projectRoot
    ? (() => {
        const rel = path.relative(projectRoot, filePath);
        if (rel && !rel.startsWith("..") && !path.isAbsolute(rel)) {
          return rel.split(path.sep).join("/");
        }
        return filePath;
      })()
    : filePath;

  const runPart = `${quoteExecutable(compilerPath, shellKind)} run ${quoteArg(target, shellKind)}`;
  if (!projectRoot) return runPart;

  const cdTarget = quoteArg(projectRoot, shellKind);
  if (shellKind === "powershell") {
    return `cd ${cdTarget}; ${runPart}`;
  }
  if (shellKind === "cmd") {
    return `cd /d ${cdTarget} && ${runPart}`;
  }
  return `cd ${cdTarget} && ${runPart}`;
}

function stripYamlComment(text) {
  let quote = "";
  for (let i = 0; i < text.length; i++) {
    const ch = text[i];
    if (quote) {
      if (ch === quote) quote = "";
      else if (quote === '"' && ch === "\\") i++;
      continue;
    }
    if (ch === '"' || ch === "'") {
      quote = ch;
    } else if (ch === "#" && (i === 0 || text[i - 1] === " " || text[i - 1] === "\t")) {
      return text.slice(0, i);
    }
  }
  return text;
}

function parseYamlScalar(raw) {
  const cleaned = stripYamlComment(String(raw || "")).trim();
  if (!cleaned || cleaned === "{}") return null;
  if (cleaned.startsWith('"') && cleaned.endsWith('"') && cleaned.length >= 2) {
    return cleaned.slice(1, -1).replace(/\\n/g, "\n").replace(/\\t/g, "\t").replace(/\\(.)/g, "$1");
  }
  if (cleaned.startsWith("'") && cleaned.endsWith("'") && cleaned.length >= 2) {
    return cleaned.slice(1, -1).replace(/''/g, "'");
  }
  return cleaned;
}

function parseManifestEntry(manifestPath) {
  let raw = "";
  try {
    raw = fs.readFileSync(manifestPath, "utf8");
  } catch (_) {
    return null;
  }

  if (/\.json$/i.test(manifestPath)) {
    try {
      const parsed = JSON.parse(raw);
      return parsed && typeof parsed.entry === "string" && parsed.entry.trim()
        ? parsed.entry.trim()
        : null;
    } catch (_) {
      return null;
    }
  }

  for (const line of raw.split(/\r?\n/)) {
    if (!line || /^\s/.test(line) || line.startsWith("#") || line.startsWith("-")) continue;
    const m = /^entry\s*:(.*)$/.exec(line);
    if (m) {
      return parseYamlScalar(m[1]);
    }
  }
  return null;
}

function isSameOrAncestor(ancestorDir, targetDir) {
  if (!ancestorDir) return false;
  const rel = path.relative(path.resolve(ancestorDir), path.resolve(targetDir));
  return rel === "" || (!rel.startsWith("..") && !path.isAbsolute(rel));
}

function findHolyPhpProject(filePath, workspaceRoot = "") {
  if (!filePath) return null;
  const startDir = path.dirname(path.resolve(filePath));
  const rootLimit = workspaceRoot && isSameOrAncestor(workspaceRoot, startDir)
    ? path.resolve(workspaceRoot)
    : "";

  let dir = startDir;
  for (let depth = 0; depth < 32; depth++) {
    for (const name of ["hphp.yaml", "hphp.json"]) {
      const manifestPath = path.join(dir, name);
      if (!fs.existsSync(manifestPath)) continue;
      let st;
      try {
        st = fs.statSync(manifestPath);
      } catch (_) {
        continue;
      }
      if (!st.isFile()) continue;

      const entryRel = parseManifestEntry(manifestPath);
      if (entryRel) {
        const entryPath = path.resolve(dir, entryRel);
        if (fs.existsSync(entryPath)) {
          return { root: dir, manifestPath, entry: entryPath };
        }
      }
      const fallbackMain = path.join(dir, "src", "main.hphp");
      if (fs.existsSync(fallbackMain)) {
        return { root: dir, manifestPath, entry: fallbackMain };
      }
      return null;
    }

    if (rootLimit && path.resolve(dir) === rootLimit) break;
    const parent = path.dirname(dir);
    if (!parent || parent === dir) break;
    dir = parent;
  }
  return null;
}

module.exports = {
  needsShellQuoting,
  detectShellKind,
  quoteExecutable,
  quoteArg,
  buildRunCommand,
  parseYamlScalar,
  parseManifestEntry,
  findHolyPhpProject,
};
