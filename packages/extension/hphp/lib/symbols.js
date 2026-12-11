/* lib/symbols.js — best-effort structure & doc-comment extractor for one HolyPHP file.
 *
 * Extracts classes, interfaces, traits, structs, enums (with cases), methods,
 * fields, constants, functions (`function` and `fn`), imports, variables, and
 * preceding doc-comments (`/** ... * /`, `/* ... * /`, `///`, `//`).
 */
"use strict";

const { stripNonCode } = require("./text");

/* Match the brace that closes the one at `open` (index of "{"). */
function matchBrace(code, open) {
  let depth = 0;
  for (let i = open; i < code.length; i++) {
    if (code[i] === "{") depth++;
    else if (code[i] === "}") {
      depth--;
      if (depth === 0) return i;
    }
  }
  return code.length - 1;
}

function lineOf(text, offset) {
  let line = 0;
  for (let i = 0; i < offset && i < text.length; i++) {
    if (text.charCodeAt(i) === 10) line++;
  }
  return line;
}

function formatDocTag(raw) {
  const t = raw.trim();
  if (t.startsWith("@param ")) return `- **@param** \`${t.slice(7).trim()}\``;
  if (t.startsWith("@return ")) return `- **@return** ${t.slice(8).trim()}`;
  if (t.startsWith("@returns ")) return `- **@return** ${t.slice(9).trim()}`;
  if (t.startsWith("@throws ")) return `- **@throws** ${t.slice(8).trim()}`;
  return raw;
}

/* Extract /** ... * / or contiguous // comment block immediately preceding `declLine` (0-based). */
function extractDocComment(text, declLine) {
  if (declLine <= 0) return "";
  const lines = text.split(/\r?\n/);
  let idx = Math.min(declLine - 1, lines.length - 1);
  /* Skip attribute lines like #[inline] immediately above the declaration. */
  while (idx >= 0 && /^\s*#\[/.test(lines[idx])) idx--;
  if (idx < 0) return "";
  const first = lines[idx].trim();
  if (!first) return "";

  if (first.endsWith("*/")) {
    let start = idx;
    while (start >= 0 && !lines[start].includes("/*")) start--;
    if (start < 0) return "";
    const out = [];
    for (let i = start; i <= idx; i++) {
      let s = lines[i].trim();
      if (i === start) s = s.replace(/^\/\*\*?/, "");
      if (i === idx) s = s.replace(/\*\/$/, "");
      s = s.trimStart();
      if (s.startsWith("*")) {
        s = s.slice(1);
        if (s.startsWith(" ")) s = s.slice(1);
      }
      s = s.trimEnd();
      if ((i === start || i === idx) && !s) continue;
      out.push(formatDocTag(s));
    }
    return out.join("\n").trim();
  }

  if (first.startsWith("//")) {
    let start = idx;
    while (start > 0 && lines[start - 1].trim().startsWith("//")) start--;
    const out = [];
    for (let i = start; i <= idx; i++) {
      let s = lines[i].trim();
      s = s.replace(/^\/\/\/?/, "");
      if (s.startsWith(" ")) s = s.slice(1);
      out.push(formatDocTag(s.trimEnd()));
    }
    return out.join("\n").trim();
  }

  return "";
}

/* "int $a, string $b = \"x\"" -> [{name,type,optional,default}] */
function parseParams(raw) {
  if (!raw || !raw.trim()) return [];
  const out = [];
  let depth = 0, cur = "";
  const parts = [];
  for (const ch of raw) {
    if (ch === "<" || ch === "[" || ch === "(") depth++;
    else if (ch === ">" || ch === "]" || ch === ")") depth--;
    if (ch === "," && depth === 0) { parts.push(cur); cur = ""; }
    else cur += ch;
  }
  if (cur.trim()) parts.push(cur);
  for (const part of parts) {
    let s = part.trim();
    if (!s) continue;
    const eq = s.indexOf("=");
    const optional = eq >= 0;
    if (optional) s = s.slice(0, eq).trim();
    const m = /(\$[A-Za-z_]\w*)\s*$/.exec(s);
    if (!m) continue;
    const type = s.slice(0, m.index).trim() || "mixed";
    out.push({ name: m[1], type, optional });
  }
  return out;
}

/* Collect the document's declarations and doc-comments. */
function collectSymbols(text) {
  const code = stripNonCode(text);
  const classes = [];
  const functions = [];
  const constants = [];
  const imports = [];
  const variables = [];

  /* classes / interfaces / traits / structs / enums, with their members */
  const classRe = /\b(class|interface|trait|struct|enum)\s+([A-Za-z_]\w*)([^{]*)\{/g;
  let m;
  while ((m = classRe.exec(code)) !== null) {
    const open = code.indexOf("{", m.index + m[0].length - 1);
    const close = matchBrace(code, open);
    const body = code.slice(open + 1, close);
    const bodyOffset = open + 1;
    const clsLine = lineOf(text, m.index);
    const cls = {
      name: m[2],
      kind: m[1],
      line: clsLine,
      offset: m.index,
      nameOffset: m.index + m[0].indexOf(m[2]),
      endOffset: close,
      extends: (/extends\s+([A-Za-z_]\w*)/.exec(m[3] || "") || [])[1] || "",
      doc: extractDocComment(text, clsLine),
      methods: [],
      fields: [],
      constants: [],
    };

    const methodRe = /\b(?:function|fn)\s+([A-Za-z_]\w*)\s*\(([^)]*)\)(?:\s*:\s*([?&A-Za-z_\[\]][\w<>\[\]|?]*))?/g;
    let mm;
    while ((mm = methodRe.exec(body)) !== null) {
      const mLine = lineOf(text, bodyOffset + mm.index);
      const prefix = body.slice(Math.max(0, mm.index - 40), mm.index);
      const visMatch = /\b(public|protected|private)\b/.exec(prefix);
      cls.methods.push({
        name: mm[1],
        params: parseParams(mm[2]),
        paramsRaw: (mm[2] || "").trim(),
        ret: mm[3] || "mixed",
        line: mLine,
        offset: bodyOffset + mm.index,
        nameOffset: bodyOffset + mm.index + mm[0].indexOf(mm[1]),
        static: /\bstatic\s+$/.test(prefix),
        visibility: visMatch ? visMatch[1] : "public",
        doc: extractDocComment(text, mLine),
      });
    }

    const fieldRe = /\b(public|protected|private|static|readonly)\s+(?:static\s+)?([?&A-Za-z_\[\]][\w<>\[\]|?]*)\s+\$([A-Za-z_]\w*)/g;
    let fm;
    while ((fm = fieldRe.exec(body)) !== null) {
      const fLine = lineOf(text, bodyOffset + fm.index);
      cls.fields.push({
        name: fm[3],
        type: fm[2],
        visibility: fm[1],
        line: fLine,
        nameOffset: bodyOffset + fm.index + fm[0].lastIndexOf(fm[3]),
        doc: extractDocComment(text, fLine),
      });
    }

    const constRe = /\bconst\s+([A-Za-z_]\w*)/g;
    let cm;
    while ((cm = constRe.exec(body)) !== null) {
      const cLine = lineOf(text, bodyOffset + cm.index);
      cls.constants.push({
        name: cm[1],
        line: cLine,
        nameOffset: bodyOffset + cm.index + cm[0].indexOf(cm[1]),
        doc: extractDocComment(text, cLine),
      });
    }

    if (m[1] === "enum") {
      const caseRe = /\bcase\s+([A-Za-z_]\w*)/g;
      let em;
      while ((em = caseRe.exec(body)) !== null) {
        const eLine = lineOf(text, bodyOffset + em.index);
        cls.constants.push({
          name: em[1],
          enumCase: true,
          line: eLine,
          nameOffset: bodyOffset + em.index + em[0].indexOf(em[1]),
          doc: extractDocComment(text, eLine),
        });
      }
    }

    classes.push(cls);
  }

  /* functions (`function` and `fn`) outside every class body */
  const fnRe = /\b(?:function|fn)\s+([A-Za-z_]\w*)\s*\(([^)]*)\)(?:\s*:\s*([?&A-Za-z_\[\]][\w<>\[\]|?]*))?/g;
  while ((m = fnRe.exec(code)) !== null) {
    const inside = classes.some((c) => m.index > c.offset && m.index < c.endOffset);
    if (inside) continue;
    const fLine = lineOf(text, m.index);
    functions.push({
      name: m[1],
      params: parseParams(m[2]),
      paramsRaw: (m[2] || "").trim(),
      ret: m[3] || "mixed",
      line: fLine,
      offset: m.index,
      nameOffset: m.index + m[0].indexOf(m[1]),
      doc: extractDocComment(text, fLine),
    });
  }

  /* top-level constants */
  const constRe = /\bconst\s+([A-Za-z_]\w*)/g;
  while ((m = constRe.exec(code)) !== null) {
    if (classes.some((c) => m.index > c.offset && m.index < c.endOffset)) continue;
    const cLine = lineOf(text, m.index);
    constants.push({
      name: m[1],
      line: cLine,
      offset: m.index,
      nameOffset: m.index + m[0].indexOf(m[1]),
      doc: extractDocComment(text, cLine),
    });
  }

  /* imports / use — read the name from the original text (the string content
   * is blanked in `code`), but only where the keyword is real code. */
  const impRe = /\b(?:import|use)\s+["']([^"']+)["']/g;
  while ((m = impRe.exec(text)) !== null) {
    if (code[m.index] !== text[m.index]) continue;
    imports.push({ name: m[1], line: lineOf(text, m.index), offset: m.index });
  }

  /* variables: `let $x: T`, `$x = ...` and parameters */
  const seen = new Set();
  const letRe = /\blet\s+(?:mut\s+)?\$([A-Za-z_]\w*)(?:\s*:\s*([?&A-Za-z_\[\]][\w<>\[\]|?]*))?/g;
  while ((m = letRe.exec(code)) !== null) {
    seen.add(m[1]);
    variables.push({ name: m[1], type: m[2] || "", line: lineOf(text, m.index), declared: true });
  }
  const assignRe = /\$([A-Za-z_]\w*)\s*(?::\s*([?&A-Za-z_\[\]][\w<>\[\]|?]*))?\s*=(?!=)/g;
  while ((m = assignRe.exec(code)) !== null) {
    if (seen.has(m[1])) continue;
    seen.add(m[1]);
    variables.push({ name: m[1], type: m[2] || "", line: lineOf(text, m.index), declared: false });
  }
  const paramRe = /\$([A-Za-z_]\w*)/g;
  while ((m = paramRe.exec(code)) !== null) {
    if (seen.has(m[1])) continue;
    seen.add(m[1]);
    variables.push({ name: m[1], type: "", line: lineOf(text, m.index), declared: false });
  }

  return { classes, functions, constants, imports, variables };
}

/* The class whose body contains `offset`, if any. */
function enclosingClass(symbols, offset) {
  let best = null;
  for (const c of symbols.classes) {
    if (offset >= c.offset && offset <= c.endOffset) {
      if (!best || c.endOffset - c.offset < best.endOffset - best.offset) best = c;
    }
  }
  return best;
}

/* The declared type of `$name` at `offset`, best effort:
 *   let $x: T      $x = new T(...)     T $x (parameter) */
function variableType(symbols, text, name, offset) {
  const esc = name.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
  const code = stripNonCode(text);
  const search = (src) => {
    let m = new RegExp("\\blet\\s+(?:mut\\s+)?\\$" + esc + "\\s*:\\s*([?&A-Za-z_\\[\\]][\\w<>\\[\\]|?]*)").exec(src);
    if (m) return m[1].replace(/^\?/, "");
    m = new RegExp("\\$" + esc + "\\s*=\\s*new\\s+([A-Za-z_][\\w]*)").exec(src);
    if (m) return m[1];
    m = new RegExp("([?&A-Za-z_\\[\\]][\\w<>\\[\\]|?]*)\\s+\\$" + esc + "\\b").exec(src);
    if (m && !/^(if|while|for|foreach|switch|return|echo|print|match|let|mut|own|global|as)$/.test(m[1])) {
      return m[1].replace(/^\?/, "");
    }
    return "";
  };
  if (typeof offset === "number" && offset > 0) {
    const before = search(code.slice(0, offset + 200));
    if (before) return before;
  }
  return search(code);
}

module.exports = { collectSymbols, enclosingClass, variableType, parseParams, matchBrace, extractDocComment };
