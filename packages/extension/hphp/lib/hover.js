/* lib/hover.js — markdown for the symbol under the cursor.
 *
 * Supports builtins, predefined constants, functions, classes, enums,
 * methods ($obj->foo(), $this->foo(), Class::bar()), fields, variables,
 * keywords, types, and renders extracted doc-comments for all user/imported symbols.
 */
"use strict";

const data = require("./data");
const { wordRangeAt } = require("./text");
const { enclosingClass, variableType } = require("./symbols");

function code(s) {
  return "```holyphp\n" + s + "\n```";
}

function findClassInChain(symbols, className, memberName, seen) {
  if (!className) return null;
  const visited = seen || new Set();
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
  if (cls.extends) return findClassInChain(symbols, cls.extends, memberName, visited);
  return null;
}

function formatMemberHover(owner, kind, m) {
  if (kind === "method") {
    const vis = m.visibility ? m.visibility + " " : "";
    const st = m.static ? "static " : "";
    const sig = `${vis}${st}function ${owner.name}::${m.name}(${m.paramsRaw || ""}): ${m.ret}`;
    return {
      word: m.name,
      markdown:
        `**${owner.name}::${m.name}** — method\n\n` +
        code(sig) +
        (m.doc ? "\n\n" + m.doc : "") +
        `\n\nDeclared on line ${m.line + 1}`,
    };
  }
  if (kind === "field") {
    const vis = m.visibility ? m.visibility + " " : "";
    const sig = `${vis}${m.type} ${owner.name}::$${m.name}`;
    return {
      word: m.name,
      markdown:
        `**${owner.name}::$${m.name}** — field\n\n` +
        code(sig) +
        (m.doc ? "\n\n" + m.doc : "") +
        `\n\nDeclared on line ${m.line + 1}`,
    };
  }
  const sig = `${owner.name}::${m.name}`;
  return {
    word: m.name,
    markdown:
      `**${sig}** — ${m.enumCase ? "enum case" : "constant"}\n\n` +
      code(sig) +
      (m.doc ? "\n\n" + m.doc : "") +
      `\n\nDeclared on line ${m.line + 1}`,
  };
}

function describeVariable(text, symbols, name, offset) {
  if (name === "this") {
    const enc = enclosingClass(symbols, offset);
    if (enc) {
      return {
        word: "$this",
        markdown:
          `**$this** — instance of \`${enc.name}\`\n\n` +
          code(`${enc.kind} ${enc.name}${enc.extends ? " extends " + enc.extends : ""}`) +
          (enc.doc ? "\n\n" + enc.doc : ""),
      };
    }
  }
  const type = variableType(symbols, text, name, offset);
  const uses = (text.match(new RegExp("\\$" + name.replace(/[.*+?^${}()|[\]\\]/g, "\\$&") + "\\b", "g")) || []).length;
  const v = symbols.variables.find((x) => x.name === name);
  const bits = [];
  if (v) bits.push("declared line " + (v.line + 1));
  bits.push("used " + uses + "×");
  if (!type) bits.push("type not inferred");
  return {
    word: "$" + name,
    markdown:
      "**$" + name + "** — variable\n\n" +
      code("$" + name + (type ? ": " + type : "")) +
      "\n\n" + bits.join(" · ") +
      "\n\n_Static view — runtime values only show while the program runs._",
  };
}

function hoverFor(text, offset, symbols) {
  const range = wordRangeAt(text, offset);
  const word = range.word;
  if (!word) return null;

  /* 1. Member or static access: `$obj->foo`, `$this->foo`, `Class::bar` */
  const before = text.slice(0, range.start);
  const memberMatch = /(\$this|\$[A-Za-z_]\w*|[A-Za-z_]\w*)\s*(\?->|->|::)\s*$/.exec(before);
  if (memberMatch) {
    const recv = memberMatch[1];
    const op = memberMatch[2];
    let clsName = "";
    if (recv === "$this" || recv === "self" || recv === "static") {
      const enc = enclosingClass(symbols, offset);
      clsName = enc ? enc.name : "";
    } else if (recv === "parent") {
      const enc = enclosingClass(symbols, offset);
      clsName = enc ? enc.extends : "";
    } else if (recv[0] === "$") {
      clsName = variableType(symbols, text, recv.slice(1), offset);
    } else if (op === "::") {
      clsName = recv;
    }
    if (clsName) {
      const found = findClassInChain(symbols, clsName, word);
      if (found) return formatMemberHover(found.owner, found.kind, found.member);
    }
    /* Fallback: search all known classes if receiver type could not be inferred */
    for (const c of symbols.classes || []) {
      const found = findClassInChain(symbols, c.name, word);
      if (found) return formatMemberHover(found.owner, found.kind, found.member);
    }
  }

  /* 2. Hovering directly on a method/field/constant declaration inside a class */
  const enc = enclosingClass(symbols, offset);
  if (enc && word[0] !== "$") {
    const found = findClassInChain(symbols, enc.name, word);
    if (found && (found.member.nameOffset === range.start || found.member.line === (text.slice(0, offset).split("\n").length - 1))) {
      return formatMemberHover(found.owner, found.kind, found.member);
    }
  }

  if (word[0] === "$") {
    return describeVariable(text, symbols, word.slice(1), offset);
  }

  const c = data.constant(word);
  if (c) {
    return {
      word,
      markdown:
        "**" + word + "** — predefined constant (" + c.type + ")\n\n" +
        code(word + " = " + c.literal) +
        "\n\n" + c.desc,
    };
  }

  const b = data.builtin(word);
  if (b) {
    let md = "**" + word + "** — builtin\n\n" + code(b.sig) + "\n\n" + (b.desc || "");
    if (b.params && b.params.length) {
      md += "\n\n**Parameters**\n\n" + b.params.map((p) =>
        `- \`${p.name}\` (\`${p.type}\`): ${p.description || "No additional parameter notes."}`
      ).join("\n");
    }
    if (b.returns) md += "\n\n**Returns:** " + b.returns;
    if (b.example) md += "\n\n**Example**\n\n" + code(b.example);
    if (b.exampleOutput) md += "\n\n_Output:_\n\n" + code(b.exampleOutput);
    if (b.seeAlso && b.seeAlso.length) md += "\n\n**See also:** " + b.seeAlso.map((x) => `\`${x}()\``).join(", ");
    if (b.authoredNoCode) md += "\n\n_This builtin has no standalone example because it is interactive, blocking, unsafe, or has external side effects._";
    if (b.unsafe) md += "\n\n⚠️ **unsafe**: only callable inside `unsafe` blocks";
    return { word, markdown: md };
  }

  const fn = symbols.functions.find((f) => f.name === word);
  if (fn) {
    return {
      word,
      markdown:
        "**" + word + "** — function\n\n" +
        code("function " + fn.name + "(" + (fn.paramsRaw || "") + "): " + fn.ret) +
        (fn.doc ? "\n\n" + fn.doc : "") +
        "\n\nDeclared on line " + (fn.line + 1),
    };
  }

  const cls = symbols.classes.find((k) => k.name === word);
  if (cls) {
    const members = [
      ...cls.methods.map((m) => "  function " + m.name + "(" + (m.paramsRaw || "") + "): " + m.ret),
      ...cls.fields.map((f) => "  " + f.type + " $" + f.name),
    ].join("\n");
    return {
      word,
      markdown:
        "**" + word + "** — " + cls.kind + "\n\n" +
        code(cls.kind + " " + cls.name + (cls.extends ? " extends " + cls.extends : "") +
          (members ? " {\n" + members + "\n}" : "")) +
        (cls.doc ? "\n\n" + cls.doc : "") +
        "\n\nDeclared on line " + (cls.line + 1),
    };
  }

  const kw = data.KEYWORDS.find((k) => k[0] === word);
  if (kw) {
    return {
      word,
      markdown: "**" + word + "** — " + kw[1] + "\n\n" + code(kw[2]),
    };
  }

  if (data.TYPES.includes(word)) {
    return { word, markdown: "**" + word + "** — type" };
  }

  if (enc) {
    const found = findClassInChain(symbols, enc.name, word);
    if (found) return formatMemberHover(found.owner, found.kind, found.member);
  }

  return null;
}

module.exports = { hoverFor, findClassInChain };
