/* lib/signature.js — which call is the cursor in, and which argument?
 *
 * Pure: given the document text and an offset, find the innermost unclosed
 * `(` and the callee before it — supporting plain calls, method calls
 * (`$obj->foo(`), static calls (`Class::bar(`), and constructors (`new Class(`).
 */
"use strict";

const { findOpenParen, countTopLevelCommas } = require("./text");

/* Keywords that take parentheses but are not calls. */
const CONTROL = new Set([
  "if", "elseif", "while", "for", "foreach", "switch", "match", "catch",
  "function", "fn", "isset", "empty",
]);

/* {name, open, active, kind, receiver} or null. `active` is 0-based. */
function signatureAt(text, offset) {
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
    receiver,
  };
}

module.exports = { signatureAt, CONTROL };
