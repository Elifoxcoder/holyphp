"use strict";
var __getOwnPropNames = Object.getOwnPropertyNames;
var __commonJS = (cb, mod) => function __require() {
  try {
    return mod || (0, cb[__getOwnPropNames(cb)[0]])((mod = { exports: {} }).exports, mod), mod.exports;
  } catch (e) {
    throw mod = 0, e;
  }
};

// lib/data.js
var require_data = __commonJS({
  "lib/data.js"(exports2, module2) {
    "use strict";
    var fs2 = require("fs");
    var path2 = require("path");
    var KEYWORDS = [
      ["if", "control", "if (cond) { ... }"],
      ["else", "control", "else { ... }"],
      ["elseif", "control", "elseif (cond) { ... }"],
      ["while", "control", "while (cond) { ... }"],
      ["for", "control", "for (init; cond; step) { ... }"],
      ["foreach", "control", "foreach ($arr as $k => $v) { ... }"],
      ["as", "control", "foreach ($arr as $v)"],
      ["in", "control", "for ($x in $items) { ... }"],
      ["switch", "control", "switch ($x) { case $v: ... break; }"],
      ["case", "control", "case value:"],
      ["default", "control", "default:"],
      ["do", "control", "do { ... } while (cond);"],
      ["match", "control", "match ($x) { $pat => $val, default => $val }"],
      ["return", "control", "return $expr;"],
      ["break", "control", "break; / break 2;"],
      ["continue", "control", "continue;"],
      ["try", "control", "try { ... } catch ($e) { ... }"],
      ["catch", "control", "catch (Exception $e) { ... }"],
      ["finally", "control", "finally { ... }"],
      ["throw", "control", 'throw new Exception("msg");'],
      ["yield", "control", "yield $value;"],
      ["function", "declaration", "function name(int $p): int { ... }"],
      ["fn", "declaration", "fn($x) => $x + 1"],
      ["class", "declaration", "class Name { public int $f; }"],
      ["interface", "declaration", "interface Name { ... }"],
      ["trait", "declaration", "trait Name { ... }"],
      ["enum", "declaration", "enum Color { Red, Green }"],
      ["extends", "declaration", "class A extends B"],
      ["implements", "declaration", "class A implements I"],
      ["new", "declaration", "new Class($args)"],
      ["this", "declaration", "$this->field"],
      ["self", "declaration", "self::method()"],
      ["parent", "declaration", "parent::__construct()"],
      ["public", "modifier", "visibility modifier"],
      ["protected", "modifier", "visibility modifier"],
      ["private", "modifier", "visibility modifier"],
      ["static", "modifier", "static member"],
      ["abstract", "modifier", "abstract class/method"],
      ["final", "modifier", "final class/method"],
      ["const", "modifier", "const NAME = value;"],
      ["global", "modifier", "global $config;"],
      ["echo", "statement", 'echo "text";'],
      ["print", "statement", "print $expr;"],
      ["unsafe", "memory", "unsafe { *$ptr ... } \u2014 raw pointer block"],
      ["own", "memory", "own T \u2014 exclusive ownership"],
      ["mut", "memory", "mut \u2014 mutable binding/reference"],
      ["let", "memory", "let $x: int = ...; typed declaration"],
      ["use", "module", "use Name;"],
      ["import", "module", 'import "module";'],
      ["export", "module", "export function name(...) { ... }"]
    ];
    var TYPES = [
      "int",
      "i8",
      "i16",
      "i32",
      "i64",
      "u8",
      "u16",
      "u32",
      "u64",
      "usize",
      "isize",
      "float",
      "f32",
      "f64",
      "double",
      "bool",
      "string",
      "str",
      "array",
      "list",
      "mixed",
      "void",
      "Vec",
      "Map",
      "Set",
      "Option",
      "Result"
    ];
    var CONSTANTS = /* @__PURE__ */ Object.create(null);
    function defineConstant(name, value, type, desc, literal) {
      CONSTANTS[name] = {
        name,
        value,
        type,
        desc,
        literal: literal === void 0 ? String(value) : literal
      };
    }
    [
      ["RESET", 0, "the terminal's default colour"],
      ["BLACK", 1, "black"],
      ["RED", 2, "red"],
      ["GREEN", 3, "green"],
      ["YELLOW", 4, "yellow"],
      ["BLUE", 5, "blue"],
      ["MAGENTA", 6, "magenta"],
      ["CYAN", 7, "cyan"],
      ["WHITE", 8, "white"],
      ["BRIGHT_BLACK", 9, "bright black (grey)"],
      ["BRIGHT_RED", 10, "bright red"],
      ["BRIGHT_GREEN", 11, "bright green"],
      ["BRIGHT_YELLOW", 12, "bright yellow"],
      ["BRIGHT_BLUE", 13, "bright blue"],
      ["BRIGHT_MAGENTA", 14, "bright magenta"],
      ["BRIGHT_CYAN", 15, "bright cyan"],
      ["BRIGHT_WHITE", 16, "bright white"]
    ].forEach(([name, value, colour]) => {
      defineConstant(
        name,
        value,
        "int",
        `ANSI colour ${value} (${colour}) \u2014 pass as the second argument of print() / println() / input().`
      );
    });
    defineConstant("PHP_INT_MAX", "9223372036854775807", "int", "Largest 64-bit signed integer.");
    defineConstant("PHP_INT_MIN", "-9223372036854775808", "int", "Smallest 64-bit signed integer.");
    defineConstant("PHP_INT_SIZE", 8, "int", "Size of an integer in bytes (always 8).");
    defineConstant("PHP_INT_DIGITS", 19, "int", "Decimal digits that fit in an integer.");
    defineConstant("PHP_FLOAT_EPSILON", 2220446049250313e-31, "float", "Smallest representable float step.");
    defineConstant("PHP_EULER", 2.718281828459045, "float", "Euler's number e.");
    defineConstant("PHP_PI", 3.141592653589793, "float", "The constant \u03C0.");
    defineConstant("M_PI", 3.141592653589793, "float", "The constant \u03C0 (math alias).");
    defineConstant("M_E", 2.718281828459045, "float", "Euler's number e (math alias).");
    defineConstant("PHP_ROUND_HALF_UP", 0, "int", "round() mode: .5 away from zero.");
    defineConstant("PHP_ROUND_HALF_DOWN", 1, "int", "round() mode: .5 towards zero.");
    defineConstant("PHP_ROUND_HALF_EVEN", 2, "int", "round() mode: .5 to the even neighbour.");
    defineConstant("PHP_ROUND_HALF_ODD", 3, "int", "round() mode: .5 to the odd neighbour.");
    defineConstant("PHP_OS", "Windows", "string", "Operating system name.", '"Windows"');
    defineConstant("PHP_EOL", "\r\n", "string", "End-of-line sequence of this platform.", '"\\r\\n"');
    defineConstant("PHP_VERSION", null, "string", "Compiler version at run time (from the runtime).", "string");
    defineConstant("PHP_SAPI", null, "string", "Server API name at run time.", "string");
    defineConstant("PHP_UNAME", null, "string", "System description at run time.", "string");
    defineConstant("PHP_TRUE", true, "bool", "Boolean true as a value.");
    defineConstant("PHP_FALSE", false, "bool", "Boolean false as a value.");
    defineConstant("PHP_NULL", null, "null", "The null value.", "null");
    defineConstant("JSON_PRETTY_PRINT", 1, "int", "json_encode() flag: indent the output.");
    defineConstant("JSON_UNESCAPED_SLASHES", 2, "int", "json_encode() flag: keep `/` unescaped.");
    defineConstant("JSON_NUMERIC_CHECK", 4, "int", "json_encode() flag: numeric strings become numbers.");
    defineConstant("JSON_FORCE_OBJECT", 8, "int", "json_encode() flag: arrays become objects.");
    defineConstant("PHP_FILE_APPEND", 8, "int", "file_put_contents() flag: append instead of replace.");
    defineConstant("PHP_FILE_IGNORE_NEW_LINES", 2, "int", "file() flag: strip trailing newlines.");
    defineConstant("PHP_FILE_SKIP_EMPTY_LINES", 4, "int", "file() flag: drop empty lines.");
    defineConstant("PHP_FILE_USE_INCLUDE_PATH", 1, "int", "file() flag: search the include path.");
    function splitParams(s) {
      const parts = [];
      let depth = 0, cur = "";
      for (const ch of s) {
        if (ch === "<" || ch === "[" || ch === "(") depth++;
        else if (ch === ">" || ch === "]" || ch === ")") depth--;
        if (ch === "," && depth === 0) {
          parts.push(cur);
          cur = "";
        } else cur += ch;
      }
      if (cur.trim()) parts.push(cur);
      return parts;
    }
    function parseSignature(sig) {
      if (typeof sig !== "string") return [];
      const open = sig.indexOf("(");
      if (open < 0) return [];
      let depth = 0, close = -1;
      for (let i = open; i < sig.length; i++) {
        if (sig[i] === "(") depth++;
        else if (sig[i] === ")") {
          depth--;
          if (depth === 0) {
            close = i;
            break;
          }
        }
      }
      const inner = sig.slice(open + 1, close < 0 ? sig.length : close).trim();
      if (!inner) return [];
      const opt = inner.indexOf("[");
      const required = opt < 0 ? inner : inner.slice(0, opt);
      const optional = opt < 0 ? "" : inner.slice(opt).replace(/[\[\]]/g, "");
      const out = [];
      const push = (raw, isOptional) => {
        let part = raw.trim();
        if (!part) return;
        const variadic = /^\.\.\./.test(part);
        if (variadic) part = part.slice(3).trim();
        const nameMatch = /(\$[A-Za-z_]\w*)\s*$/.exec(part);
        const name = nameMatch ? nameMatch[1] : "";
        let type = nameMatch ? part.slice(0, nameMatch.index).trim() : part;
        if (!type) type = "mixed";
        out.push({ name, type, optional: isOptional, variadic });
      };
      for (const p of splitParams(required)) push(p, false);
      for (const p of splitParams(optional)) push(p, true);
      return out;
    }
    function returnType(sig) {
      const m = /\)\s*:\s*(.+)$/.exec(sig || "");
      return m ? m[1].trim() : "";
    }
    var cache = null;
    function load() {
      if (cache) return cache;
      const sourcePath = path2.join(__dirname, "..", "data", "builtins.json");
      const bundledPath = path2.join(__dirname, "data", "builtins.json");
      const file = fs2.existsSync(sourcePath) ? sourcePath : bundledPath;
      let builtins = [];
      try {
        const raw = JSON.parse(fs2.readFileSync(file, "utf8"));
        builtins = raw.builtins || [];
      } catch (e) {
        builtins = [];
      }
      const byName = /* @__PURE__ */ new Map();
      for (const b of builtins) {
        const parsed = parseSignature(b.sig);
        if (b.params && b.params.length) {
          b.params = b.params.map((p, i) => ({
            ...parsed[i],
            ...p,
            optional: p.optional === void 0 ? !!(parsed[i] && parsed[i].optional) : p.optional,
            variadic: p.variadic === void 0 ? !!(parsed[i] && parsed[i].variadic) : p.variadic
          }));
        } else b.params = parsed;
        b.ret = returnType(b.sig);
        b.constant = Object.prototype.hasOwnProperty.call(CONSTANTS, b.name);
        byName.set(b.name, b);
      }
      cache = { builtins, byName, constants: CONSTANTS };
      return cache;
    }
    function builtin(name) {
      return load().byName.get(name) || null;
    }
    function isConstant(name) {
      return Object.prototype.hasOwnProperty.call(CONSTANTS, name);
    }
    function constant(name) {
      return isConstant(name) ? CONSTANTS[name] : null;
    }
    module2.exports = {
      KEYWORDS,
      TYPES,
      CONSTANTS,
      load,
      builtin,
      isConstant,
      constant,
      parseSignature,
      returnType,
      splitParams
    };
  }
});

// lib/text.js
var require_text = __commonJS({
  "lib/text.js"(exports2, module2) {
    "use strict";
    function lineStarts2(text) {
      const starts = [0];
      for (let i = 0; i < text.length; i++) {
        if (text.charCodeAt(i) === 10) starts.push(i + 1);
      }
      return starts;
    }
    function positionAt2(text, offset, starts) {
      const s = starts || lineStarts2(text);
      let lo = 0, hi = s.length - 1;
      while (lo < hi) {
        const mid = lo + hi + 1 >> 1;
        if (s[mid] <= offset) lo = mid;
        else hi = mid - 1;
      }
      return { line: lo, character: offset - s[lo] };
    }
    function offsetAt2(text, line, character, starts) {
      const s = starts || lineStarts2(text);
      const l = Math.max(0, Math.min(line, s.length - 1));
      const lineEnd = l + 1 < s.length ? s[l + 1] - 1 : text.length;
      return Math.max(s[l], Math.min(s[l] + Math.max(0, character), lineEnd));
    }
    function lineText(text, line, starts) {
      const s = starts || lineStarts2(text);
      const l = Math.max(0, Math.min(line, s.length - 1));
      const end = l + 1 < s.length ? s[l + 1] - 1 : text.length;
      let out = text.slice(s[l], end);
      if (out.endsWith("\r")) out = out.slice(0, -1);
      return out;
    }
    var WORD_CHAR = /[A-Za-z0-9_$]/;
    function wordRangeAt(text, offset) {
      let start = offset, end = offset;
      while (start > 0 && WORD_CHAR.test(text[start - 1])) start--;
      while (end < text.length && WORD_CHAR.test(text[end])) end++;
      return { start, end, word: text.slice(start, end) };
    }
    function linePrefix(text, offset, starts) {
      const s = starts || lineStarts2(text);
      const p = positionAt2(text, offset, s);
      return text.slice(s[p.line], offset);
    }
    function stripNonCode2(text) {
      const out = text.split("");
      let i = 0;
      const n = text.length;
      const blank = (from, to) => {
        for (let k = from; k < to && k < n; k++) {
          if (out[k] !== "\n" && out[k] !== "\r") out[k] = " ";
        }
      };
      while (i < n) {
        const c = text[i];
        const d = i + 1 < n ? text[i + 1] : "";
        if (c === "/" && d === "/") {
          let j = i;
          while (j < n && text[j] !== "\n") j++;
          blank(i, j);
          i = j;
        } else if (c === "#" && d !== "[") {
          let j = i;
          while (j < n && text[j] !== "\n") j++;
          blank(i, j);
          i = j;
        } else if (c === "/" && d === "*") {
          let j = i + 2;
          while (j < n && !(text[j] === "*" && text[j + 1] === "/")) j++;
          j = Math.min(n, j + 2);
          blank(i, j);
          i = j;
        } else if (c === '"' || c === "'") {
          let j = i + 1;
          while (j < n && text[j] !== c) {
            if (text[j] === "\\") j++;
            if (text[j] === "\n") break;
            j++;
          }
          j = Math.min(n, j + 1);
          blank(i + 1, j - 1);
          i = j;
        } else {
          i++;
        }
      }
      return out.join("");
    }
    function countTopLevelCommas(text, from, to) {
      let depth = 0, count = 0;
      for (let i = from; i < to; i++) {
        const c = text[i];
        if (c === '"' || c === "'") {
          i++;
          while (i < to && text[i] !== c) {
            if (text[i] === "\\") i++;
            i++;
          }
        } else if (c === "(" || c === "[" || c === "{") depth++;
        else if (c === ")" || c === "]" || c === "}") depth--;
        else if (c === "," && depth === 0) count++;
      }
      return count;
    }
    function findOpenParen(text, offset) {
      const stack = [];
      for (let i = 0; i < offset; i++) {
        const c = text[i];
        if (c === '"' || c === "'") {
          i++;
          while (i < offset && text[i] !== c) {
            if (text[i] === "\\") i++;
            i++;
          }
        } else if (c === "/" && text[i + 1] === "/") {
          while (i < offset && text[i] !== "\n") i++;
        } else if (c === "/" && text[i + 1] === "*") {
          i += 2;
          while (i < offset && !(text[i] === "*" && text[i + 1] === "/")) i++;
          i++;
        } else if (c === "#" && text[i + 1] !== "[") {
          while (i < offset && text[i] !== "\n") i++;
        } else if (c === "(") {
          stack.push(i);
        } else if (c === ")") {
          stack.pop();
        }
      }
      return stack.length ? stack[stack.length - 1] : -1;
    }
    module2.exports = {
      lineStarts: lineStarts2,
      positionAt: positionAt2,
      offsetAt: offsetAt2,
      lineText,
      wordRangeAt,
      linePrefix,
      stripNonCode: stripNonCode2,
      countTopLevelCommas,
      findOpenParen,
      WORD_CHAR
    };
  }
});

// lib/symbols.js
var require_symbols = __commonJS({
  "lib/symbols.js"(exports2, module2) {
    "use strict";
    var { stripNonCode: stripNonCode2 } = require_text();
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
    function extractDocComment(text, declLine) {
      if (declLine <= 0) return "";
      const lines = text.split(/\r?\n/);
      let idx = Math.min(declLine - 1, lines.length - 1);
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
    function parseParams(raw) {
      if (!raw || !raw.trim()) return [];
      const out = [];
      let depth = 0, cur = "";
      const parts = [];
      for (const ch of raw) {
        if (ch === "<" || ch === "[" || ch === "(") depth++;
        else if (ch === ">" || ch === "]" || ch === ")") depth--;
        if (ch === "," && depth === 0) {
          parts.push(cur);
          cur = "";
        } else cur += ch;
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
    function collectSymbols2(text) {
      const code = stripNonCode2(text);
      const classes = [];
      const functions = [];
      const constants = [];
      const imports = [];
      const variables = [];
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
          constants: []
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
            doc: extractDocComment(text, mLine)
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
            doc: extractDocComment(text, fLine)
          });
        }
        const constRe2 = /\bconst\s+([A-Za-z_]\w*)/g;
        let cm;
        while ((cm = constRe2.exec(body)) !== null) {
          const cLine = lineOf(text, bodyOffset + cm.index);
          cls.constants.push({
            name: cm[1],
            line: cLine,
            nameOffset: bodyOffset + cm.index + cm[0].indexOf(cm[1]),
            doc: extractDocComment(text, cLine)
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
              doc: extractDocComment(text, eLine)
            });
          }
        }
        classes.push(cls);
      }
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
          doc: extractDocComment(text, fLine)
        });
      }
      const constRe = /\bconst\s+([A-Za-z_]\w*)/g;
      while ((m = constRe.exec(code)) !== null) {
        if (classes.some((c) => m.index > c.offset && m.index < c.endOffset)) continue;
        const cLine = lineOf(text, m.index);
        constants.push({
          name: m[1],
          line: cLine,
          offset: m.index,
          nameOffset: m.index + m[0].indexOf(m[1]),
          doc: extractDocComment(text, cLine)
        });
      }
      const impRe = /\b(?:import|use)\s+["']([^"']+)["']/g;
      while ((m = impRe.exec(text)) !== null) {
        if (code[m.index] !== text[m.index]) continue;
        imports.push({ name: m[1], line: lineOf(text, m.index), offset: m.index });
      }
      const seen = /* @__PURE__ */ new Set();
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
    function enclosingClass2(symbols, offset) {
      let best = null;
      for (const c of symbols.classes) {
        if (offset >= c.offset && offset <= c.endOffset) {
          if (!best || c.endOffset - c.offset < best.endOffset - best.offset) best = c;
        }
      }
      return best;
    }
    function variableType2(symbols, text, name, offset) {
      const esc = name.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
      const code = stripNonCode2(text);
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
    module2.exports = { collectSymbols: collectSymbols2, enclosingClass: enclosingClass2, variableType: variableType2, parseParams, matchBrace, extractDocComment };
  }
});

// lib/complete.js
var require_complete = __commonJS({
  "lib/complete.js"(exports2, module2) {
    "use strict";
    var data2 = require_data();
    var { linePrefix, findOpenParen } = require_text();
    var { enclosingClass: enclosingClass2, variableType: variableType2 } = require_symbols();
    function receiverExpr(prefix) {
      const t = prefix.replace(/(?:\?->|->|::)\s*$/, "");
      const m = /(\$this|\$[A-Za-z_]\w*|[A-Za-z_]\w*)\s*$/.exec(t);
      return m ? m[1] : "";
    }
    function isTypePosition(text, offset) {
      const open = findOpenParen(text, offset);
      if (open >= 0) {
        const before = text.slice(0, open);
        if (/\b(?:function|fn)\s+[A-Za-z_]\w*\s*$/.test(before) || /\bfn\s*$/.test(before)) return true;
      }
      const lp = linePrefix(text, offset);
      if (/\blet\s+(?:mut\s+)?\$[A-Za-z_]\w*\s*:\s*[A-Za-z_]*$/.test(lp)) return true;
      if (/\bconst\s+[A-Za-z_]\w*\s*:\s*[A-Za-z_]*$/.test(lp)) return true;
      if (/\b(?:implements|extends)\s+[A-Za-z_, ]*$/.test(lp)) return true;
      return false;
    }
    function completionContext2(text, offset) {
      const lp = linePrefix(text, offset);
      const word = (/[A-Za-z0-9_$]*$/.exec(lp) || [""])[0];
      const before = lp.slice(0, lp.length - word.length);
      if (/(?:\?->|->)\s*$/.test(before)) {
        return { kind: "member", prefix: word, receiver: receiverExpr(before) };
      }
      if (/::\s*$/.test(before)) {
        return { kind: "static", prefix: word, receiver: receiverExpr(before) };
      }
      if (/\bnew\s+$/.test(before)) return { kind: "class", prefix: word };
      if (isTypePosition(text, offset)) return { kind: "type", prefix: word };
      if (/\b(?:function|fn)\s+$/.test(before)) return { kind: "function-name", prefix: word };
      if (/\b(?:let|const|global)\s+\$?$/.test(before)) return { kind: "declare", prefix: word };
      return { kind: "general", prefix: word };
    }
    function classMembers2(symbols, className, seen) {
      const name = (className || "").replace(/^\\/, "");
      if (!name) return [];
      const visited = seen || /* @__PURE__ */ new Set();
      if (visited.has(name)) return [];
      visited.add(name);
      const cls = symbols.classes.find((c) => c.name === name);
      if (!cls) return [];
      const out = [];
      for (const m of cls.methods) out.push({ ...m, kind: "method", owner: cls.name });
      for (const f of cls.fields) out.push({ ...f, kind: "field", owner: cls.name });
      for (const c of cls.constants) out.push({ ...c, kind: "constant", owner: cls.name });
      if (cls.extends) out.push(...classMembers2(symbols, cls.extends, visited));
      return out;
    }
    function resolveReceiver2(symbols, text, receiver, offset) {
      if (!receiver) return "";
      if (receiver === "$this" || receiver === "self" || receiver === "static") {
        const c = enclosingClass2(symbols, offset);
        return c ? c.name : "";
      }
      if (receiver === "parent") {
        const c = enclosingClass2(symbols, offset);
        return c && c.extends ? c.extends : "";
      }
      if (receiver[0] === "$") return variableType2(symbols, text, receiver.slice(1), offset);
      return receiver;
    }
    function docBlock(code) {
      return "```holyphp\n" + code + "\n```";
    }
    function builtinItem(b) {
      if (b.constant) {
        const c = data2.constant(b.name);
        return {
          label: b.name,
          kind: "constant",
          detail: `${b.name} = ${c ? c.literal : "?"} \xB7 ${c ? c.type : "int"}`,
          documentation: (c ? c.desc : "") + "\n\n" + docBlock(`${b.name} = ${c ? c.literal : "?"}`),
          insertText: b.name,
          snippet: false,
          sortText: "3" + b.name
        };
      }
      const insertParams = b.params.filter((p) => !p.optional);
      const snippet = insertParams.length ? b.name + "(" + insertParams.map((p, i) => "${" + (i + 1) + ":" + (p.name || "arg" + (i + 1)) + "}").join(", ") + ")$0" : b.name + "()$0";
      return {
        label: b.name,
        kind: "function",
        detail: b.sig + (b.unsafe ? "  (unsafe)" : ""),
        documentation: (b.desc || "builtin") + (b.unsafe ? "\n\n\u26A0\uFE0F only callable inside `unsafe` blocks" : "") + "\n\n" + docBlock(b.sig),
        insertText: snippet,
        snippet: true,
        sortText: "2" + b.name
      };
    }
    function functionItem(f) {
      const req = (f.params || []).filter((p) => !p.optional);
      const snippet = req.length ? f.name + "(" + req.map((p, i) => "${" + (i + 1) + ":" + p.name + "}").join(", ") + ")$0" : f.name + "()$0";
      const sig = `function ${f.name}(${f.paramsRaw || ""}): ${f.ret}`;
      return {
        label: f.name,
        kind: "function",
        detail: `function (${f.paramsRaw || ""}): ${f.ret}`,
        documentation: docBlock(sig) + (f.doc ? "\n\n" + f.doc : ""),
        insertText: snippet,
        snippet: true,
        sortText: "1" + f.name
      };
    }
    function memberItem(m) {
      if (m.kind === "method") {
        const req = (m.params || []).filter((p) => !p.optional);
        const snippet = req.length ? m.name + "(" + req.map((p, i) => "${" + (i + 1) + ":" + p.name + "}").join(", ") + ")$0" : m.name + "()$0";
        const sig2 = `${m.owner}::${m.name}(${m.paramsRaw || ""}): ${m.ret}`;
        return {
          label: m.name,
          kind: "method",
          detail: sig2,
          documentation: docBlock(sig2) + (m.doc ? "\n\n" + m.doc : ""),
          insertText: snippet,
          snippet: true,
          sortText: "0" + m.name
        };
      }
      if (m.kind === "field") {
        const sig2 = `${m.owner}.$${m.name}: ${m.type}`;
        return {
          label: m.name,
          kind: "field",
          detail: sig2,
          documentation: docBlock(`$${m.name}: ${m.type}`) + (m.doc ? "\n\n" + m.doc : ""),
          insertText: m.name,
          snippet: false,
          sortText: "0" + m.name
        };
      }
      const sig = `${m.owner}::${m.name}`;
      return {
        label: m.name,
        kind: "constant",
        detail: sig,
        documentation: docBlock(sig) + (m.doc ? "\n\n" + m.doc : ""),
        insertText: m.name,
        snippet: false,
        sortText: "0" + m.name
      };
    }
    function variableItem(v) {
      const type = v.type ? ": " + v.type : "";
      return {
        label: "$" + v.name,
        kind: "variable",
        detail: "$" + v.name + type,
        documentation: v.declared ? `Declared on line ${v.line + 1}` : void 0,
        insertText: "$" + v.name,
        snippet: false,
        sortText: "0" + v.name
      };
    }
    function buildItems2(ctx, symbols, text, offset, model) {
      const d = model || data2.load();
      const items = [];
      if (ctx.kind === "member" || ctx.kind === "static") {
        const type = resolveReceiver2(symbols, text, ctx.receiver, offset);
        const members = type ? classMembers2(symbols, type) : symbols.classes.flatMap((c) => classMembers2(symbols, c.name));
        const seen = /* @__PURE__ */ new Set();
        for (const m of members) {
          if (ctx.kind === "member" && m.name === "__construct") continue;
          if (seen.has(m.kind + m.name)) continue;
          seen.add(m.kind + m.name);
          items.push(memberItem(m));
        }
        return items;
      }
      if (ctx.kind === "class") {
        for (const c of symbols.classes) {
          items.push({
            label: c.name,
            kind: "class",
            detail: `${c.kind} ${c.name}${c.extends ? " extends " + c.extends : ""}`,
            documentation: docBlock(`${c.kind} ${c.name}`) + (c.doc ? "\n\n" + c.doc : ""),
            insertText: c.name,
            snippet: false,
            sortText: "0" + c.name
          });
        }
        return items;
      }
      if (ctx.kind === "type") {
        for (const t of data2.TYPES) {
          items.push({
            label: t,
            kind: "type",
            detail: "HolyPHP type",
            insertText: t,
            snippet: false,
            sortText: "0" + t
          });
        }
        for (const c of symbols.classes) {
          items.push({
            label: c.name,
            kind: "class",
            detail: `${c.kind} ${c.name}`,
            documentation: c.doc || void 0,
            insertText: c.name,
            snippet: false,
            sortText: "0" + c.name
          });
        }
        return items;
      }
      if (ctx.kind === "function-name") {
        return items;
      }
      if (ctx.kind === "declare") {
        for (const t of data2.TYPES) {
          items.push({
            label: t,
            kind: "type",
            detail: "HolyPHP type",
            insertText: t,
            snippet: false,
            sortText: "0" + t
          });
        }
        return items;
      }
      for (const v of symbols.variables) items.push(variableItem(v));
      for (const f of symbols.functions) items.push(functionItem(f));
      for (const c of symbols.classes) {
        items.push({
          label: c.name,
          kind: "class",
          detail: `${c.kind} ${c.name}`,
          documentation: c.doc ? docBlock(`${c.kind} ${c.name}`) + "\n\n" + c.doc : void 0,
          insertText: c.name,
          snippet: false,
          sortText: "1" + c.name
        });
      }
      for (const c of symbols.constants) {
        items.push({
          label: c.name,
          kind: "constant",
          detail: "const " + c.name,
          documentation: c.doc || void 0,
          insertText: c.name,
          snippet: false,
          sortText: "1" + c.name
        });
      }
      for (const b of d.builtins) items.push(builtinItem(b));
      for (const [w, kind, detail] of data2.KEYWORDS) {
        items.push({
          label: w,
          kind: "keyword",
          detail: "HolyPHP " + (kind === "statement" ? "statement" : "keyword"),
          documentation: docBlock(detail),
          insertText: w,
          snippet: false,
          sortText: "3" + w
        });
      }
      for (const t of data2.TYPES) {
        items.push({
          label: t,
          kind: "type",
          detail: "HolyPHP type",
          insertText: t,
          snippet: false,
          sortText: "4" + t
        });
      }
      return items;
    }
    function replaceStart2(text, offset) {
      const m = /\$?(?:[A-Za-z_]|[^\x00-\x7f])(?:\w|[^\x00-\x7f])*$|\$$/.exec(text.slice(0, offset));
      return m ? offset - m[0].length : offset;
    }
    module2.exports = {
      completionContext: completionContext2,
      replaceStart: replaceStart2,
      buildItems: buildItems2,
      classMembers: classMembers2,
      resolveReceiver: resolveReceiver2,
      isTypePosition,
      receiverExpr
    };
  }
});

// lib/hover.js
var require_hover = __commonJS({
  "lib/hover.js"(exports2, module2) {
    "use strict";
    var data2 = require_data();
    var { wordRangeAt } = require_text();
    var { enclosingClass: enclosingClass2, variableType: variableType2 } = require_symbols();
    function code(s) {
      return "```holyphp\n" + s + "\n```";
    }
    function findClassInChain2(symbols, className, memberName, seen) {
      if (!className) return null;
      const visited = seen || /* @__PURE__ */ new Set();
      if (visited.has(className)) return null;
      visited.add(className);
      const cls = (symbols.classes || []).find((c) => c.name === className);
      if (!cls) return null;
      const method = cls.methods.find((x) => x.name === memberName);
      if (method) return { kind: "method", owner: cls, member: method };
      const field = cls.fields.find((x) => x.name === memberName);
      if (field) return { kind: "field", owner: cls, member: field };
      const cnst = cls.constants.find((x) => x.name === memberName);
      if (cnst) return { kind: "constant", owner: cls, member: cnst };
      if (cls.extends) return findClassInChain2(symbols, cls.extends, memberName, visited);
      return null;
    }
    function formatMemberHover(owner, kind, m) {
      if (kind === "method") {
        const vis = m.visibility ? m.visibility + " " : "";
        const st = m.static ? "static " : "";
        const sig2 = `${vis}${st}function ${owner.name}::${m.name}(${m.paramsRaw || ""}): ${m.ret}`;
        return {
          word: m.name,
          markdown: `**${owner.name}::${m.name}** \u2014 method

` + code(sig2) + (m.doc ? "\n\n" + m.doc : "") + `

Declared on line ${m.line + 1}`
        };
      }
      if (kind === "field") {
        const vis = m.visibility ? m.visibility + " " : "";
        const sig2 = `${vis}${m.type} ${owner.name}::$${m.name}`;
        return {
          word: m.name,
          markdown: `**${owner.name}::$${m.name}** \u2014 field

` + code(sig2) + (m.doc ? "\n\n" + m.doc : "") + `

Declared on line ${m.line + 1}`
        };
      }
      const sig = `${owner.name}::${m.name}`;
      return {
        word: m.name,
        markdown: `**${sig}** \u2014 ${m.enumCase ? "enum case" : "constant"}

` + code(sig) + (m.doc ? "\n\n" + m.doc : "") + `

Declared on line ${m.line + 1}`
      };
    }
    function describeVariable(text, symbols, name, offset) {
      if (name === "this") {
        const enc = enclosingClass2(symbols, offset);
        if (enc) {
          return {
            word: "$this",
            markdown: `**$this** \u2014 instance of \`${enc.name}\`

` + code(`${enc.kind} ${enc.name}${enc.extends ? " extends " + enc.extends : ""}`) + (enc.doc ? "\n\n" + enc.doc : "")
          };
        }
      }
      const type = variableType2(symbols, text, name, offset);
      const uses = (text.match(new RegExp("\\$" + name.replace(/[.*+?^${}()|[\]\\]/g, "\\$&") + "\\b", "g")) || []).length;
      const v = symbols.variables.find((x) => x.name === name);
      const bits = [];
      if (v) bits.push("declared line " + (v.line + 1));
      bits.push("used " + uses + "\xD7");
      if (!type) bits.push("type not inferred");
      return {
        word: "$" + name,
        markdown: "**$" + name + "** \u2014 variable\n\n" + code("$" + name + (type ? ": " + type : "")) + "\n\n" + bits.join(" \xB7 ") + "\n\n_Static view \u2014 runtime values only show while the program runs._"
      };
    }
    function hoverFor2(text, offset, symbols) {
      const range = wordRangeAt(text, offset);
      const word = range.word;
      if (!word) return null;
      const before = text.slice(0, range.start);
      const memberMatch = /(\$this|\$[A-Za-z_]\w*|[A-Za-z_]\w*)\s*(\?->|->|::)\s*$/.exec(before);
      if (memberMatch) {
        const recv = memberMatch[1];
        const op = memberMatch[2];
        let clsName = "";
        if (recv === "$this" || recv === "self" || recv === "static") {
          const enc2 = enclosingClass2(symbols, offset);
          clsName = enc2 ? enc2.name : "";
        } else if (recv === "parent") {
          const enc2 = enclosingClass2(symbols, offset);
          clsName = enc2 ? enc2.extends : "";
        } else if (recv[0] === "$") {
          clsName = variableType2(symbols, text, recv.slice(1), offset);
        } else if (op === "::") {
          clsName = recv;
        }
        if (clsName) {
          const found = findClassInChain2(symbols, clsName, word);
          if (found) return formatMemberHover(found.owner, found.kind, found.member);
        }
        for (const c2 of symbols.classes || []) {
          const found = findClassInChain2(symbols, c2.name, word);
          if (found) return formatMemberHover(found.owner, found.kind, found.member);
        }
      }
      const enc = enclosingClass2(symbols, offset);
      if (enc && word[0] !== "$") {
        const found = findClassInChain2(symbols, enc.name, word);
        if (found && (found.member.nameOffset === range.start || found.member.line === text.slice(0, offset).split("\n").length - 1)) {
          return formatMemberHover(found.owner, found.kind, found.member);
        }
      }
      if (word[0] === "$") {
        return describeVariable(text, symbols, word.slice(1), offset);
      }
      const c = data2.constant(word);
      if (c) {
        return {
          word,
          markdown: "**" + word + "** \u2014 predefined constant (" + c.type + ")\n\n" + code(word + " = " + c.literal) + "\n\n" + c.desc
        };
      }
      const b = data2.builtin(word);
      if (b) {
        let md = "**" + word + "** \u2014 builtin\n\n" + code(b.sig) + "\n\n" + (b.desc || "");
        if (b.params && b.params.length) {
          md += "\n\n**Parameters**\n\n" + b.params.map(
            (p) => `- \`${p.name}\` (\`${p.type}\`): ${p.description || "No additional parameter notes."}`
          ).join("\n");
        }
        if (b.returns) md += "\n\n**Returns:** " + b.returns;
        if (b.example) md += "\n\n**Example**\n\n" + code(b.example);
        if (b.exampleOutput) md += "\n\n_Output:_\n\n" + code(b.exampleOutput);
        if (b.seeAlso && b.seeAlso.length) md += "\n\n**See also:** " + b.seeAlso.map((x) => `\`${x}()\``).join(", ");
        if (b.authoredNoCode) md += "\n\n_This builtin has no standalone example because it is interactive, blocking, unsafe, or has external side effects._";
        if (b.unsafe) md += "\n\n\u26A0\uFE0F **unsafe**: only callable inside `unsafe` blocks";
        return { word, markdown: md };
      }
      const fn = symbols.functions.find((f) => f.name === word);
      if (fn) {
        return {
          word,
          markdown: "**" + word + "** \u2014 function\n\n" + code("function " + fn.name + "(" + (fn.paramsRaw || "") + "): " + fn.ret) + (fn.doc ? "\n\n" + fn.doc : "") + "\n\nDeclared on line " + (fn.line + 1)
        };
      }
      const cls = symbols.classes.find((k) => k.name === word);
      if (cls) {
        const members = [
          ...cls.methods.map((m) => "  function " + m.name + "(" + (m.paramsRaw || "") + "): " + m.ret),
          ...cls.fields.map((f) => "  " + f.type + " $" + f.name)
        ].join("\n");
        return {
          word,
          markdown: "**" + word + "** \u2014 " + cls.kind + "\n\n" + code(cls.kind + " " + cls.name + (cls.extends ? " extends " + cls.extends : "") + (members ? " {\n" + members + "\n}" : "")) + (cls.doc ? "\n\n" + cls.doc : "") + "\n\nDeclared on line " + (cls.line + 1)
        };
      }
      const kw = data2.KEYWORDS.find((k) => k[0] === word);
      if (kw) {
        return {
          word,
          markdown: "**" + word + "** \u2014 " + kw[1] + "\n\n" + code(kw[2])
        };
      }
      if (data2.TYPES.includes(word)) {
        return { word, markdown: "**" + word + "** \u2014 type" };
      }
      if (enc) {
        const found = findClassInChain2(symbols, enc.name, word);
        if (found) return formatMemberHover(found.owner, found.kind, found.member);
      }
      return null;
    }
    module2.exports = { hoverFor: hoverFor2, findClassInChain: findClassInChain2 };
  }
});

// lib/signature.js
var require_signature = __commonJS({
  "lib/signature.js"(exports2, module2) {
    "use strict";
    var { findOpenParen, countTopLevelCommas } = require_text();
    var CONTROL = /* @__PURE__ */ new Set([
      "if",
      "elseif",
      "while",
      "for",
      "foreach",
      "switch",
      "match",
      "catch",
      "function",
      "fn",
      "isset",
      "empty"
    ]);
    function signatureAt2(text, offset) {
      const open = findOpenParen(text, offset);
      if (open < 0) return null;
      const before = text.slice(0, open);
      const m = /([A-Za-z_]\w*)\s*$/.exec(before);
      if (!m) return null;
      const name = m[1];
      if (CONTROL.has(name)) return null;
      const pre = before.slice(0, m.index);
      let kind = "call";
      let receiver = "";
      const mem = /(\$this|\$[A-Za-z_]\w*|[A-Za-z_]\w*)\s*(\?->|->|::)\s*$/.exec(pre);
      if (mem) {
        kind = mem[2] === "::" ? "static" : "method";
        receiver = mem[1];
      } else if (/\bnew\s+$/.test(pre)) {
        kind = "new";
      }
      return {
        name,
        open,
        active: countTopLevelCommas(text, open + 1, offset),
        kind,
        receiver
      };
    }
    module2.exports = { signatureAt: signatureAt2, CONTROL };
  }
});

// lib/format.js
var require_format = __commonJS({
  "lib/format.js"(exports2, module2) {
    "use strict";
    var { stripNonCode: stripNonCode2 } = require_text();
    function formatIndentation2(text, tabSize, insertSpaces) {
      const newline = text.includes("\r\n") ? "\r\n" : "\n";
      const sourceLines = text.split(/\r?\n/);
      const codeLines = stripNonCode2(text).split(/\r?\n/);
      const unit = insertSpaces === false ? "	" : " ".repeat(Math.max(1, Math.min(16, tabSize || 4)));
      let depth = 0;
      const formatted = sourceLines.map((line, i) => {
        const code = codeLines[i] || "";
        const body = line.trim();
        if (!body) return "";
        const leading = /^\s*(}+)/.exec(code);
        const closes = leading ? leading[1].length : 0;
        const indent = Math.max(0, depth - closes);
        let balance = 0;
        for (const ch of code) {
          if (ch === "{") balance++;
          else if (ch === "}") balance--;
        }
        depth = Math.max(0, depth + balance);
        return unit.repeat(indent) + body;
      });
      return formatted.join(newline);
    }
    module2.exports = { formatIndentation: formatIndentation2 };
  }
});

// server.js
var fs = require("fs");
var path = require("path");
var { fileURLToPath, pathToFileURL } = require("url");
var data = require_data();
var { collectSymbols, variableType, enclosingClass } = require_symbols();
var { stripNonCode, lineStarts, positionAt, offsetAt } = require_text();
var { completionContext, buildItems, replaceStart, resolveReceiver, classMembers } = require_complete();
var { hoverFor, findClassInChain } = require_hover();
var { signatureAt } = require_signature();
var { formatIndentation } = require_format();
var CompletionItemKind = {
  Text: 1,
  Method: 2,
  Function: 3,
  Constructor: 4,
  Field: 5,
  Variable: 6,
  Class: 7,
  Interface: 8,
  Module: 9,
  Property: 10,
  Unit: 11,
  Value: 12,
  Enum: 13,
  Keyword: 14,
  Snippet: 15,
  Color: 16,
  File: 17,
  Reference: 18,
  Folder: 19,
  EnumMember: 20,
  Constant: 21,
  Struct: 22,
  TypeParameter: 25
};
var SymbolKind = {
  File: 1,
  Module: 2,
  Namespace: 3,
  Package: 4,
  Class: 5,
  Method: 6,
  Property: 7,
  Field: 8,
  Constructor: 9,
  Enum: 10,
  Interface: 11,
  Function: 12,
  Variable: 13,
  Constant: 14,
  EnumMember: 22,
  Struct: 23
};
var kindMap = {
  variable: CompletionItemKind.Variable,
  function: CompletionItemKind.Function,
  method: CompletionItemKind.Method,
  field: CompletionItemKind.Field,
  class: CompletionItemKind.Class,
  constant: CompletionItemKind.Constant,
  keyword: CompletionItemKind.Keyword,
  type: CompletionItemKind.TypeParameter
};
var Doc = class {
  constructor(uri, text, version) {
    this.uri = uri;
    this.text = text;
    this.version = version || 1;
    this._starts = null;
    this._symbols = null;
  }
  getText() {
    return this.text;
  }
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
};
var docs = /* @__PURE__ */ new Map();
var diskCache = /* @__PURE__ */ new Map();
var shutdownRequested = false;
var nextReqId = 1;
var pendingClientRequests = /* @__PURE__ */ new Map();
function sendRaw(obj) {
  const body = Buffer.from(JSON.stringify(obj), "utf8");
  const header = Buffer.from(`Content-Length: ${body.length}\r
\r
`, "ascii");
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
function uriToFsPath(uri) {
  try {
    if (String(uri).startsWith("file://")) return fileURLToPath(uri);
  } catch (_) {
  }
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
    } catch (_) {
    }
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
function mergedSymbolsFor(doc) {
  const own = doc.symbols();
  const classes = [...own.classes];
  const functions = [...own.functions];
  const constants = [...own.constants];
  const imports = [...own.imports];
  const variables = [...own.variables];
  const seenFiles = /* @__PURE__ */ new Set([doc.uri]);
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
    const entry = openDoc ? { uri, text: openDoc.getText(), symbols: openDoc.symbols(), doc: openDoc } : readDiskSymbols(resolved);
    if (!entry) continue;
    extraDocs.push(entry);
    for (const c of entry.symbols.classes) classes.push({ ...c, _uri: uri, _text: entry.text });
    for (const f of entry.symbols.functions) functions.push({ ...f, _uri: uri, _text: entry.text });
    for (const k of entry.symbols.constants) constants.push({ ...k, _uri: uri, _text: entry.text });
    for (const imp of entry.symbols.imports) queue.push({ fromUri: uri, spec: imp.name });
  }
  return { classes, functions, constants, imports, variables, _extraDocs: extraDocs };
}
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
  while (m = re.exec(text)) {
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
function handleInitialize() {
  return {
    capabilities: {
      textDocumentSync: { openClose: true, change: 2, save: { includeText: false } },
      completionProvider: { triggerCharacters: ["$", ">", ":", '"', "'", "/"], resolveProvider: false },
      hoverProvider: true,
      signatureHelpProvider: { triggerCharacters: ["(", ","], retriggerCharacters: [","] },
      documentSymbolProvider: true,
      workspaceSymbolProvider: true,
      definitionProvider: true,
      referencesProvider: true,
      renameProvider: { prepareProvider: true },
      codeActionProvider: { codeActionKinds: ["quickfix"] },
      documentFormattingProvider: true,
      inlayHintProvider: true
    },
    serverInfo: { name: "HolyPHP Language Server", version: "0.4.0" }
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
  for (const diagnostic of context && context.diagnostics || []) {
    const candidates = [];
    let m = /undefined function ['"]?([A-Za-z_]\w*)\(\)/i.exec(diagnostic.message);
    if (m) candidates.push({ bad: m[1], known: knownFunctions });
    m = /undefined variable \$([A-Za-z_]\w*)/i.exec(diagnostic.message);
    if (m) candidates.push({ bad: "$" + m[1], known: knownVariables });
    m = /unknown type ['"]?([A-Za-z_]\w*)/i.exec(diagnostic.message);
    if (m) candidates.push({ bad: m[1], known: knownTypes });
    for (const { bad, known } of candidates) {
      const ranked = [...new Set(known)].map((name) => ({ name, score: editDistance(bad.toLowerCase(), name.toLowerCase()) })).filter((item) => item.score > 0 && item.score <= Math.min(3, Math.max(1, Math.floor(bad.length / 2)))).sort((a, b) => a.score - b.score || a.name.localeCompare(b.name));
      for (const suggestion of ranked.slice(0, 3)) {
        actions.push({
          title: `Replace with '${suggestion.name}'`,
          kind: "quickfix",
          diagnostics: [diagnostic],
          edit: { changes: { [doc.uri]: [{ range: diagnostic.range, newText: suggestion.name }] } }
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
    const names = await sendClientRequest("holyphp/workspaceImports", { uri: doc.uri, prefix: importPrefix[1] }) || [];
    const start = doc.positionAt(offset - importPrefix[1].length);
    return names.map((name) => ({
      label: name,
      kind: CompletionItemKind.File,
      detail: "HolyPHP project module",
      textEdit: { range: { start, end: params.position }, newText: name },
      insertText: name,
      sortText: name
    }));
  }
  const varRange = { start: doc.positionAt(replaceStart(text, offset)), end: params.position };
  return buildItems(completionContext(text, offset), symbols, text, offset).map((it) => ({
    label: it.label,
    kind: kindMap[it.kind] || CompletionItemKind.Text,
    detail: it.detail,
    documentation: it.documentation ? { kind: "markdown", value: it.documentation } : void 0,
    insertText: it.insertText,
    insertTextFormat: it.snippet ? 2 : 1,
    sortText: it.sortText,
    ...!it.snippet && it.insertText && it.insertText.startsWith("$") ? { textEdit: { range: varRange, newText: it.insertText }, filterText: it.insertText } : {}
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
      const label2 = `${found.owner.name}::${m.name}(${m.paramsRaw || ""}): ${m.ret}`;
      const paramsInfo2 = m.params || [];
      return {
        signatures: [{
          label: label2,
          documentation: m.doc ? { kind: "markdown", value: m.doc } : void 0,
          parameters: paramsInfo2.map((p) => ({ label: p.name + (p.type ? `: ${p.type}` : "") }))
        }],
        activeSignature: 0,
        activeParameter: Math.min(call.active, Math.max(0, paramsInfo2.length - 1))
      };
    }
    return null;
  }
  if (call.kind === "new") {
    const found = findClassInChain(symbols, call.name, "__construct");
    if (found && found.kind === "method") {
      const m = found.member;
      const label2 = `new ${found.owner.name}(${m.paramsRaw || ""})`;
      const paramsInfo2 = m.params || [];
      return {
        signatures: [{
          label: label2,
          documentation: m.doc ? { kind: "markdown", value: m.doc } : void 0,
          parameters: paramsInfo2.map((p) => ({ label: p.name + (p.type ? `: ${p.type}` : "") }))
        }],
        activeSignature: 0,
        activeParameter: Math.min(call.active, Math.max(0, paramsInfo2.length - 1))
      };
    }
    return null;
  }
  const b = data.builtin(call.name);
  const fn = symbols.functions.find((f) => f.name === call.name);
  if (!b && !fn) return null;
  const label = b ? b.sig : `function ${fn.name}(${fn.paramsRaw || ""}): ${fn.ret}`;
  const paramsInfo = b ? b.params : fn.params;
  const documentation = b ? b.desc : fn.doc ? { kind: "markdown", value: fn.doc } : void 0;
  return {
    signatures: [{
      label,
      documentation,
      parameters: paramsInfo.map((p) => ({
        label: p.name + (p.type ? `: ${p.type}` : ""),
        documentation: b && b.params && (b.params.find((x) => x.name === p.name) || {}).description
      }))
    }],
    activeSignature: 0,
    activeParameter: Math.min(call.active, Math.max(0, paramsInfo.length - 1))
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
      children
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
          location: { uri: doc.uri, range: { start: { line: s.line, character: 0 }, end: { line: s.line, character: s.name.length } } }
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
  for (const candidateDoc of docs.values()) {
    for (const symbol of flatSymbolsFor(candidateDoc)) {
      if (symbol.name !== word.name) continue;
      if (owner && symbol.owner !== owner && symbol.kind !== SymbolKind.Class) continue;
      return { uri: candidateDoc.uri, range: rangeAt(candidateDoc, symbol.nameOffset, symbol.name.length) };
    }
  }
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
    while (m = re.exec(code)) {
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
  const declared = [...docs.values()].some(
    (candidateDoc) => flatSymbolsFor(candidateDoc).some((symbol) => symbol.name === word.name) || candidateDoc.symbols().variables.some((v) => v.name === word.name)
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
    while (m = re.exec(code)) edits.push({ range: rangeAt(candidateDoc, m.index, word.name.length), newText: newName });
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
  while (m = re.exec(code)) {
    const varEnd = m.index + m[0].indexOf(m[1]) + m[1].length;
    const pos = doc.positionAt(varEnd);
    if (range && (pos.line < range.start.line || pos.line > range.end.line)) continue;
    hints.push({ position: pos, label: `: ${m[2]}`, kind: 1 });
  }
  return hints;
}
async function dispatch(msg) {
  if (msg.id !== void 0 && !msg.method) {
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
    if (id !== void 0) sendResult(id, null);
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
      if (td.version !== void 0) doc.version = td.version;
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
  if (id === void 0) return;
  try {
    switch (method) {
      case "initialize":
        return sendResult(id, handleInitialize(p));
      case "textDocument/completion":
        return sendResult(id, await handleCompletion(p));
      case "textDocument/hover":
        return sendResult(id, handleHover(p));
      case "textDocument/signatureHelp":
        return sendResult(id, handleSignatureHelp(p));
      case "textDocument/documentSymbol":
        return sendResult(id, handleDocumentSymbol(p));
      case "workspace/symbol":
        return sendResult(id, await handleWorkspaceSymbol(p));
      case "textDocument/definition":
        return sendResult(id, await handleDefinition(p));
      case "textDocument/references":
        return sendResult(id, await handleReferences(p));
      case "textDocument/prepareRename":
        return sendResult(id, await handlePrepareRename(p));
      case "textDocument/rename":
        return sendResult(id, await handleRename(p));
      case "textDocument/codeAction":
        return sendResult(id, handleCodeAction(p));
      case "textDocument/formatting":
        return sendResult(id, handleDocumentFormatting(p));
      case "textDocument/inlayHint":
        return sendResult(id, handleInlayHint(p));
      default:
        return sendError(id, -32601, `Method not found: ${method}`);
    }
  } catch (err) {
    sendError(id, -32603, err && err.message ? err.message : String(err));
  }
}
var rxBuffer = Buffer.alloc(0);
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
