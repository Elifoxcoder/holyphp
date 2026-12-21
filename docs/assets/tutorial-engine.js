/* tutorial-engine.js — Playable HolyPHP Quest engine, sandbox interpreter,
   Beginner Error Doctor, real-compiler bridge, and CodeMirror hphp wiring. */
(function (root) {
  "use strict";

  /* =========================================================================
     1. HolyPHP 2.4.0 Client-Side Sandbox Interpreter (for instant 0ms play)
     ========================================================================= */

  const TYPE_NAMES = new Set(["int", "float", "bool", "string", "array", "mixed", "void", "own", "Rc"]);
  const KEYWORDS = new Set([
    "function", "return", "if", "elseif", "else", "while", "for", "foreach", "as",
    "break", "continue", "match", "default", "class", "extends", "pub", "public",
    "private", "protected", "new", "echo", "print", "true", "false", "null", "and", "or"
  ]);

  class HphpError extends Error {
    constructor(message, line = 1, kind = "compile", doctor = "") {
      super(message);
      this.line = line;
      this.kind = kind;
      this.doctor = doctor;
    }
  }

  class BreakSignal {}
  class ContinueSignal {}
  class ReturnSignal { constructor(value) { this.value = value; } }

  function hphpTypeOf(val) {
    if (val === null || val === undefined) return "null";
    if (typeof val === "boolean") return "bool";
    if (typeof val === "string") return "string";
    if (typeof val === "number") return Number.isInteger(val) && !val.__isFloat ? "int" : "float";
    if (val && val.__hphpType === "float") return "float";
    if (val && val.__hphpType === "array") return "array";
    if (val && val.__hphpType === "object") return val.className;
    return "mixed";
  }

  function unwrapVal(v) {
    return v && v.__hphpType === "float" ? v.value : v;
  }

  function makeFloat(n) {
    return { __hphpType: "float", value: Number(n) };
  }

  function makeArray(entries = []) {
    return { __hphpType: "array", map: new Map(entries), nextIdx: 0 };
  }

  function cloneValue(v) {
    if (v && v.__hphpType === "array") {
      const copy = { __hphpType: "array", map: new Map(), nextIdx: v.nextIdx };
      for (const [k, val] of v.map.entries()) copy.map.set(k, cloneValue(val));
      return copy;
    }
    return v;
  }

  function toDisplayString(v) {
    if (v === null || v === undefined) return "";
    if (typeof v === "boolean") return v ? "1" : "";
    if (v && v.__hphpType === "float") {
      const n = v.value;
      if (Object.is(n, -0)) return "0";
      return String(n);
    }
    if (typeof v === "number") return String(v);
    if (typeof v === "string") return v;
    if (v && v.__hphpType === "array") return "Array";
    if (v && v.__hphpType === "object") return v.className;
    return String(v);
  }

  function toNumber(v) {
    if (v && v.__hphpType === "float") return v.value;
    if (typeof v === "number") return v;
    if (typeof v === "boolean") return v ? 1 : 0;
    if (typeof v === "string") {
      const n = Number(v);
      return Number.isNaN(n) ? 0 : n;
    }
    return 0;
  }

  function isTruthy(v) {
    const raw = unwrapVal(v);
    if (raw === null || raw === undefined || raw === false || raw === 0 || raw === "" || raw === "0") return false;
    if (raw && raw.__hphpType === "array") return raw.map.size > 0;
    return true;
  }

  function typeMatches(declared, val) {
    if (!declared || declared === "mixed") return true;
    const actual = hphpTypeOf(val);
    if (declared === actual) return true;
    if (declared === "float" && actual === "int") return true;
    return false;
  }

  /* ---------- Lexer ---------- */
  function tokenize(src) {
    const tokens = [];
    let i = 0, line = 1;
    const n = src.length;
    const push = (type, value, tokLine = line) => tokens.push({ type, value, line: tokLine });

    while (i < n) {
      const c = src[i];
      if (c === "\r") { i++; continue; }
      if (c === "\n") { push("NL", "\n", line); line++; i++; continue; }
      if (c === " " || c === "\t") { i++; continue; }

      // comments
      if (c === "/" && src[i + 1] === "/") {
        while (i < n && src[i] !== "\n") i++;
        continue;
      }
      if (c === "#" && src[i + 1] !== "[") {
        while (i < n && src[i] !== "\n") i++;
        continue;
      }
      if (c === "/" && src[i + 1] === "*") {
        const startLine = line;
        i += 2;
        let closed = false;
        while (i < n) {
          if (src[i] === "\n") line++;
          if (src[i] === "*" && src[i + 1] === "/") { i += 2; closed = true; break; }
          i++;
        }
        if (!closed) {
          throw new HphpError("error: unterminated block comment", startLine, "compile",
            "You started a multi-line comment with <code>/*</code> but forgot to close it with <code>*/</code>.");
        }
        continue;
      }

      // double-quoted string
      if (c === '"') {
        const startLine = line;
        i++;
        let raw = "";
        let closed = false;
        while (i < n) {
          const ch = src[i];
          if (ch === "\n") { line++; break; }
          if (ch === "\\") {
            if (i + 1 < n) { raw += "\\" + src[i + 1]; i += 2; continue; }
            break;
          }
          if (ch === '"') { i++; closed = true; break; }
          raw += ch;
          i++;
        }
        if (!closed) {
          throw new HphpError("error: unterminated string literal", startLine, "compile",
            "You opened a text string with <code>\"</code> on line " + startLine + " but forgot the closing <code>\"</code> at the end of the text.");
        }
        push("DSTR", raw, startLine);
        continue;
      }

      // single-quoted string
      if (c === "'") {
        const startLine = line;
        i++;
        let raw = "";
        let closed = false;
        while (i < n) {
          const ch = src[i];
          if (ch === "\n") { line++; break; }
          if (ch === "\\") {
            if (i + 1 < n && (src[i + 1] === "'" || src[i + 1] === "\\")) {
              raw += src[i + 1]; i += 2; continue;
            }
          }
          if (ch === "'") { i++; closed = true; break; }
          raw += ch;
          i++;
        }
        if (!closed) {
          throw new HphpError("error: unterminated string literal", startLine, "compile",
            "You opened a text string with <code>'</code> on line " + startLine + " but forgot the closing <code>'</code>.");
        }
        push("SSTR", raw, startLine);
        continue;
      }

      // variables $name
      if (c === "$") {
        const startLine = line;
        if (i + 1 < n && /[0-9]/.test(src[i + 1])) {
          let bad = "$";
          i++;
          while (i < n && /[A-Za-z0-9_]/.test(src[i])) bad += src[i++];
          throw new HphpError(`error: invalid variable name ${bad}`, startLine, "compile",
            `Variable names cannot start with a number (<code>${bad}</code>). Start with a letter or underscore after <code>$</code>, like <code>$place1</code>.`);
        }
        let j = i + 1;
        while (j < n && /[A-Za-z0-9_]/.test(src[j])) j++;
        if (j === i + 1) {
          throw new HphpError("error: expected variable name after '$'", startLine, "compile",
            "A <code>$</code> must be followed by a variable name made of letters, numbers, or underscores — for example <code>$score</code>.");
        }
        push("VAR", src.slice(i, j), startLine);
        i = j;
        continue;
      }

      // numbers
      if (/[0-9]/.test(c)) {
        const startLine = line;
        let j = i;
        let isFloat = false;
        if (c === "0" && (src[i + 1] === "x" || src[i + 1] === "X")) {
          j += 2;
          while (j < n && /[0-9a-fA-F]/.test(src[j])) j++;
          push("INT", parseInt(src.slice(i, j), 16), startLine);
          i = j;
          continue;
        }
        while (j < n && /[0-9]/.test(src[j])) j++;
        if (src[j] === "." && /[0-9]/.test(src[j + 1] || "")) {
          isFloat = true;
          j++;
          while (j < n && /[0-9]/.test(src[j])) j++;
        }
        const text = src.slice(i, j);
        push(isFloat ? "FLOAT" : "INT", Number(text), startLine);
        i = j;
        continue;
      }

      // identifiers & keywords
      if (/[A-Za-z_]/.test(c)) {
        const startLine = line;
        let j = i;
        while (j < n && /[A-Za-z0-9_]/.test(src[j])) j++;
        const word = src.slice(i, j);
        if (KEYWORDS.has(word)) push("KW", word, startLine);
        else push("IDENT", word, startLine);
        i = j;
        continue;
      }

      // 3-char operators
      const s3 = src.slice(i, i + 3);
      if (s3 === "===" || s3 === "!==" || s3 === "<=>") {
        push("OP", s3, line); i += 3; continue;
      }
      // 2-char operators
      const s2 = src.slice(i, i + 2);
      if (["==", "!=", "<=", ">=", "&&", "||", "??", "=>", "->", "**", "++", "--", "+=", "-=", "*=", "/=", "%=", ".=", ".."].includes(s2)) {
        push("OP", s2, line); i += 2; continue;
      }
      // 1-char punctuation / operators
      if ("+-*/%.=<>!&?:;,(){}[]".includes(c)) {
        push("OP", c, line); i++; continue;
      }
      throw new HphpError(`error: unexpected character '${c}'`, line, "compile",
        `HolyPHP didn't recognize the symbol <code>${c}</code> on line ${line}. Check for stray characters or smart quotes.`);
    }
    push("EOF", "", line);
    return tokens;
  }

  /* ---------- Parser ---------- */
  function parse(tokens) {
    let pos = 0;

    const skipNL = () => { while (pos < tokens.length && tokens[pos].type === "NL") pos++; };
    const peek = (offset = 0) => {
      let idx = pos, seen = 0;
      while (idx < tokens.length) {
        if (tokens[idx].type !== "NL") {
          if (seen === offset) return tokens[idx];
          seen++;
        }
        idx++;
      }
      return tokens[tokens.length - 1];
    };
    const peekRaw = () => tokens[pos] || tokens[tokens.length - 1];
    const next = () => { skipNL(); return tokens[pos++]; };
    const isOp = (v) => peek().type === "OP" && peek().value === v;
    const isKw = (v) => peek().type === "KW" && peek().value === v;
    const matchOp = (v) => { if (isOp(v)) { next(); return true; } return false; };
    const matchKw = (v) => { if (isKw(v)) { next(); return true; } return false; };
    const expectOp = (v, hint) => {
      if (isOp(v)) return next();
      const t = peek();
      throw new HphpError(`error: expected '${v}', found '${t.value || "end of file"}'`, t.line, "compile",
        hint || `Expected <code>${v}</code> near line ${t.line}. Check matching parentheses <code>()</code> and curly braces <code>{}</code>.`);
    };
    const consumeTerm = () => {
      while (pos < tokens.length && (tokens[pos].type === "NL" || (tokens[pos].type === "OP" && tokens[pos].value === ";"))) {
        pos++;
      }
    };
    const atStmtEnd = () => {
      const t = peekRaw();
      return t.type === "NL" || t.type === "EOF" || (t.type === "OP" && (t.value === ";" || t.value === "}"));
    };

    function parseProgram() {
      const body = [];
      consumeTerm();
      while (peek().type !== "EOF") {
        body.push(parseStmt());
        consumeTerm();
      }
      return { type: "Program", body };
    }

    function parseBlock() {
      const open = expectOp("{", "Expected <code>{</code> to open a code block.");
      const body = [];
      consumeTerm();
      while (peek().type !== "EOF" && !isOp("}")) {
        body.push(parseStmt());
        consumeTerm();
      }
      if (!matchOp("}")) {
        throw new HphpError("error: expected '}' ('}' to close block), found ''", peek().line, "compile",
          `You opened a block with <code>{</code> on line ${open.line}, so you need a matching <code>}</code> to close it.`);
      }
      return body;
    }

    function parseStmt() {
      const t = peek();
      if (isKw("echo") || isKw("print")) {
        const kw = next();
        const expr = parseExpr();
        return { type: "Echo", expr, newline: kw.value === "echo", line: kw.line };
      }
      if (isKw("if")) return parseIf();
      if (isKw("while")) return parseWhile();
      if (isKw("for")) return parseFor();
      if (isKw("foreach")) return parseForeach();
      if (isKw("function")) return parseFunction(null);
      if (isKw("class")) return parseClass();
      if (isKw("return")) {
        const kw = next();
        const expr = atStmtEnd() ? null : parseExpr();
        return { type: "Return", expr, line: kw.line };
      }
      if (isKw("break")) { const kw = next(); return { type: "Break", line: kw.line }; }
      if (isKw("continue")) { const kw = next(); return { type: "Continue", line: kw.line }; }

      // Typed variable declaration: $name: int = expr
      if (t.type === "VAR" && peek(1).type === "OP" && peek(1).value === ":") {
        const vtok = next();
        next(); // ':'
        const typeTok = next();
        const typeName = typeTok.value;
        expectOp("=", `After declaring <code>${vtok.value}: ${typeName}</code>, assign a starting value with <code>=</code>.`);
        const value = parseExpr();
        return { type: "TypedDecl", name: vtok.value, declaredType: typeName, value, line: vtok.line };
      }

      // Borrow reference: $b = &$a
      if (t.type === "VAR" && peek(1).type === "OP" && peek(1).value === "=" && peek(2).type === "OP" && peek(2).value === "&" && peek(3).type === "VAR") {
        const left = next();
        next(); // '='
        next(); // '&'
        const target = next();
        return { type: "BorrowRef", name: left.value, target: target.value, line: left.line };
      }

      const expr = parseExpr();
      return { type: "ExprStmt", expr, line: t.line };
    }

    function parseIf() {
      const kw = next();
      expectOp("(", "Put the condition inside parentheses after <code>if</code>, like <code>if ($score >= 10)</code>.");
      const cond = parseExpr();
      expectOp(")", "Close the <code>if (...)</code> condition with <code>)</code>.");
      const thenBody = parseBlock();
      const branches = [{ cond, body: thenBody, line: kw.line }];
      let elseBody = null;
      while (isKw("elseif") || (isKw("else") && peek(1).type === "KW" && peek(1).value === "if")) {
        const btok = next();
        if (btok.value === "else") next();
        expectOp("(");
        const c = parseExpr();
        expectOp(")");
        branches.push({ cond: c, body: parseBlock(), line: btok.line });
      }
      if (matchKw("else")) {
        elseBody = parseBlock();
      }
      return { type: "If", branches, elseBody, line: kw.line };
    }

    function parseWhile() {
      const kw = next();
      expectOp("(");
      const cond = parseExpr();
      expectOp(")");
      const body = parseBlock();
      return { type: "While", cond, body, line: kw.line };
    }

    function parseFor() {
      const kw = next();
      expectOp("(");
      let init = null;
      if (!isOp(";")) init = parseStmt();
      expectOp(";", "A <code>for</code> loop has 3 parts separated by <code>;</code>: <code>for ($i = 1; $i <= 5; $i++)</code>.");
      let cond = null;
      if (!isOp(";")) cond = parseExpr();
      expectOp(";", "Separate the <code>for</code> loop condition and step with <code>;</code>.");
      let step = null;
      if (!isOp(")")) step = parseExpr();
      expectOp(")");
      const body = parseBlock();
      return { type: "For", init, cond, step, body, line: kw.line };
    }

    function parseForeach() {
      const kw = next();
      expectOp("(");
      const iterable = parseExpr();
      if (!matchKw("as")) {
        throw new HphpError("error: expected 'as' in foreach", peek().line, "compile",
          "Write <code>foreach ($items as $item)</code> (or <code>foreach ($map as $key => $val)</code>).");
      }
      const firstVar = next();
      if (firstVar.type !== "VAR") {
        throw new HphpError("error: expected variable in foreach", firstVar.line, "compile",
          "Remember the <code>$</code> sign on the loop variable, like <code>foreach ($fruits as $fruit)</code>.");
      }
      let keyVar = null, valVar = firstVar.value;
      if (matchOp("=>")) {
        const secondVar = next();
        if (secondVar.type !== "VAR") throw new HphpError("error: expected value variable after '=>'", secondVar.line);
        keyVar = firstVar.value;
        valVar = secondVar.value;
      }
      expectOp(")");
      const body = parseBlock();
      return { type: "Foreach", iterable, keyVar, valVar, body, line: kw.line };
    }

    function parseFunction(visibility) {
      const kw = next(); // 'function'
      const nameTok = next();
      if (nameTok.type !== "IDENT" && nameTok.type !== "KW") {
        throw new HphpError("error: expected function name", nameTok.line, "compile",
          "Give your function a name after <code>function</code>, like <code>function double(int $n): int</code>.");
      }
      expectOp("(");
      const params = [];
      if (!isOp(")")) {
        do {
          let pType = null;
          let byRef = false;
          if (peek().type === "IDENT" && (peek(1).type === "VAR" || (peek(1).type === "OP" && peek(1).value === "&"))) {
            pType = next().value;
          }
          if (matchOp("&")) byRef = true;
          const pVar = next();
          if (pVar.type !== "VAR") {
            throw new HphpError("error: expected parameter variable", pVar.line, "compile",
              "Function parameters need a <code>$</code> sign, like <code>function greet(string $name)</code>.");
          }
          let def = null;
          if (matchOp("=")) def = parseExpr();
          params.push({ name: pVar.value, paramType: pType, byRef, defaultExpr: def });
        } while (matchOp(","));
      }
      expectOp(")");
      let returnType = null;
      if (matchOp(":")) {
        returnType = next().value;
      }
      const body = parseBlock();
      return { type: "FunctionDecl", name: nameTok.value, visibility: visibility || "pub", params, returnType, body, line: kw.line };
    }

    function parseClass() {
      const kw = next(); // 'class'
      const nameTok = next();
      let parent = null;
      if (matchKw("extends")) parent = next().value;
      expectOp("{");
      const props = [];
      const methods = [];
      consumeTerm();
      while (peek().type !== "EOF" && !isOp("}")) {
        let vis = "pub";
        if (isKw("pub") || isKw("public") || isKw("private") || isKw("protected")) {
          vis = next().value === "private" ? "private" : "pub";
        }
        if (isKw("function")) {
          methods.push(parseFunction(vis));
        } else {
          let propType = null;
          if (peek().type === "IDENT" && peek(1).type === "VAR") propType = next().value;
          const pVar = next();
          if (pVar.type !== "VAR") {
            throw new HphpError(`error: unexpected token '${pVar.value}' inside class ${nameTok.value}`, pVar.line);
          }
          let def = null;
          if (matchOp("=")) def = parseExpr();
          props.push({ name: pVar.value.slice(1), visibility: vis, propType, defaultExpr: def });
        }
        consumeTerm();
      }
      expectOp("}");
      return { type: "ClassDecl", name: nameTok.value, parent, props, methods, line: kw.line };
    }

    /* ---------- Expressions ---------- */
    function parseExpr() { return parseAssign(); }

    function parseAssign() {
      const left = parseTernary();
      const t = peek();
      if (t.type === "OP" && ["=", "+=", "-=", "*=", "/=", "%=", ".="].includes(t.value)) {
        const op = next();
        const right = parseAssign();
        return { type: "Assign", op: op.value, left, right, line: op.line };
      }
      return left;
    }

    function parseTernary() {
      let expr = parseNullCoalesce();
      if (matchOp("?")) {
        const thenExpr = parseExpr();
        expectOp(":", "Ternary expressions need both parts: <code>condition ? valueIfTrue : valueIfFalse</code>.");
        const elseExpr = parseTernary();
        return { type: "Ternary", cond: expr, thenExpr, elseExpr, line: expr.line };
      }
      return expr;
    }

    function parseNullCoalesce() {
      let left = parseOr();
      while (matchOp("??")) {
        left = { type: "Binary", op: "??", left, right: parseOr(), line: left.line };
      }
      return left;
    }

    function parseOr() {
      let left = parseAnd();
      while (matchOp("||") || matchKw("or")) {
        left = { type: "Binary", op: "||", left, right: parseAnd(), line: left.line };
      }
      return left;
    }

    function parseAnd() {
      let left = parseEquality();
      while (matchOp("&&") || matchKw("and")) {
        left = { type: "Binary", op: "&&", left, right: parseEquality(), line: left.line };
      }
      return left;
    }

    function parseEquality() {
      let left = parseComparison();
      while (peek().type === "OP" && ["==", "!=", "===", "!==", "<=>"].includes(peek().value)) {
        const op = next();
        left = { type: "Binary", op: op.value, left, right: parseComparison(), line: op.line };
      }
      return left;
    }

    function parseComparison() {
      let left = parseConcat();
      while (peek().type === "OP" && ["<", ">", "<=", ">="].includes(peek().value)) {
        const op = next();
        left = { type: "Binary", op: op.value, left, right: parseConcat(), line: op.line };
      }
      return left;
    }

    function parseConcat() {
      let left = parseAdd();
      while (isOp(".")) {
        const op = next();
        left = { type: "Binary", op: ".", left, right: parseAdd(), line: op.line };
      }
      return left;
    }

    function parseAdd() {
      let left = parseMul();
      while (peek().type === "OP" && (peek().value === "+" || peek().value === "-")) {
        const op = next();
        left = { type: "Binary", op: op.value, left, right: parseMul(), line: op.line };
      }
      return left;
    }

    function parseMul() {
      let left = parseUnary();
      while (peek().type === "OP" && ["*", "/", "%"].includes(peek().value)) {
        const op = next();
        left = { type: "Binary", op: op.value, left, right: parseUnary(), line: op.line };
      }
      return left;
    }

    function parseUnary() {
      if (peek().type === "OP" && (peek().value === "!" || peek().value === "-" || peek().value === "+")) {
        const op = next();
        return { type: "Unary", op: op.value, arg: parseUnary(), line: op.line };
      }
      return parsePower();
    }

    function parsePower() {
      let left = parsePostfix();
      if (matchOp("**")) {
        return { type: "Binary", op: "**", left, right: parseUnary(), line: left.line };
      }
      return left;
    }

    function parsePostfix() {
      let expr = parsePrimary();
      while (true) {
        if (matchOp("(")) {
          const args = [];
          if (!isOp(")")) {
            do { args.push(parseExpr()); } while (matchOp(","));
          }
          expectOp(")");
          expr = { type: "Call", callee: expr, args, line: expr.line };
        } else if (matchOp("[")) {
          if (matchOp("]")) {
            expr = { type: "ArrayPushTarget", object: expr, line: expr.line };
          } else {
            const index = parseExpr();
            expectOp("]");
            expr = { type: "Index", object: expr, index, line: expr.line };
          }
        } else if (matchOp("->")) {
          const prop = next();
          if (prop.type === "VAR") {
            throw new HphpError(`error: unexpected '${prop.value}' after '->'`, prop.line, "compile",
              `Don't put a <code>$</code> after <code>-&gt;</code>! Write <code>$this-&gt;${prop.value.slice(1)}</code> instead of <code>$this-&gt;${prop.value}</code>.`);
          }
          if (matchOp("(")) {
            const args = [];
            if (!isOp(")")) {
              do { args.push(parseExpr()); } while (matchOp(","));
            }
            expectOp(")");
            expr = { type: "MethodCall", object: expr, method: prop.value, args, line: prop.line };
          } else {
            expr = { type: "PropAccess", object: expr, prop: prop.value, line: prop.line };
          }
        } else if (peek().type === "OP" && (peek().value === "++" || peek().value === "--")) {
          const op = next();
          expr = { type: "Postfix", op: op.value, target: expr, line: op.line };
        } else {
          break;
        }
      }
      return expr;
    }

    function parsePrimary() {
      const t = peek();
      if (t.type === "INT") { next(); return { type: "Literal", value: t.value, line: t.line }; }
      if (t.type === "FLOAT") { next(); return { type: "Literal", value: makeFloat(t.value), line: t.line }; }
      if (t.type === "DSTR") { next(); return { type: "DString", raw: t.value, line: t.line }; }
      if (t.type === "SSTR") { next(); return { type: "SString", raw: t.value, line: t.line }; }
      if (t.type === "KW" && t.value === "true") { next(); return { type: "Literal", value: true, line: t.line }; }
      if (t.type === "KW" && t.value === "false") { next(); return { type: "Literal", value: false, line: t.line }; }
      if (t.type === "KW" && t.value === "null") { next(); return { type: "Literal", value: null, line: t.line }; }
      if (t.type === "VAR") { next(); return { type: "Var", name: t.value, line: t.line }; }

      if (isKw("new")) {
        const kw = next();
        const cls = next();
        const args = [];
        if (matchOp("(")) {
          if (!isOp(")")) {
            do { args.push(parseExpr()); } while (matchOp(","));
          }
          expectOp(")");
        }
        return { type: "NewExpr", className: cls.value, args, line: kw.line };
      }

      if (isKw("match")) {
        const kw = next();
        expectOp("(");
        const subject = parseExpr();
        expectOp(")");
        expectOp("{");
        const arms = [];
        consumeTerm();
        while (peek().type !== "EOF" && !isOp("}")) {
          let isDefault = false;
          const patterns = [];
          if (matchKw("default") || (peek().type === "IDENT" && peek().value === "_")) {
            if (peek().type === "IDENT" && peek().value === "_") next();
            isDefault = true;
          } else {
            do { patterns.push(parseExpr()); } while (matchOp(","));
          }
          expectOp("=>", "In a <code>match</code> arm, separate the pattern and result with <code>=&gt;</code>.");
          const result = parseExpr();
          arms.push({ isDefault, patterns, result });
          matchOp(",");
          consumeTerm();
        }
        expectOp("}");
        return { type: "Match", subject, arms, line: kw.line };
      }

      if (matchOp("[")) {
        const items = [];
        if (!isOp("]")) {
          do {
            if (isOp("]")) break;
            const first = parseExpr();
            if (matchOp("=>")) {
              const val = parseExpr();
              items.push({ key: first, value: val });
            } else {
              items.push({ key: null, value: first });
            }
          } while (matchOp(","));
        }
        expectOp("]");
        return { type: "ArrayLit", items, line: t.line };
      }

      if (matchOp("(")) {
        const inner = parseExpr();
        expectOp(")");
        return inner;
      }

      if (t.type === "IDENT") {
        next();
        return { type: "Ident", name: t.value, line: t.line };
      }

      throw new HphpError(`error: unexpected token '${t.value || t.type}'`, t.line, "compile",
        `Unexpected <code>${t.value || "end of line"}</code> on line ${t.line}. Check for a missing value, quote, or operator.`);
    }

    return parseProgram();
  }

  /* ---------- Evaluator ---------- */
  function evaluate(ast) {
    const output = [];
    const tips = [];
    const functions = new Map();
    const classes = new Map();
    let steps = 0;
    const MAX_STEPS = 25000;

    function tick(line) {
      if (++steps > MAX_STEPS) {
        throw new HphpError("error: execution limit reached (possible infinite loop)", line, "runtime",
          "Your loop ran over 25,000 steps without stopping! Check that your loop counter actually moves toward the stop condition (for example, <code>$i++</code> in a <code>while</code> loop).");
      }
    }

    function createEnv(parent = null) {
      return { vars: new Map(), parent };
    }

    function getBinding(env, name) {
      if (env.vars.has(name)) return env.vars.get(name);
      return null;
    }

    function findSimilarVar(env, name) {
      const lower = name.toLowerCase();
      for (const k of env.vars.keys()) {
        if (k.toLowerCase() === lower && k !== name) return k;
      }
      return null;
    }

    function checkBorrowConflict(env, name, line) {
      for (const [bName, b] of env.vars.entries()) {
        if (b.borrowedFrom === name) {
          throw new HphpError(
            `error: cannot mutate ${name} while a shared borrow through ${bName} is live`,
            line,
            "compile",
            `HolyPHP's borrow checker stopped a memory bug before running! Because <code>${bName} = &amp;${name}</code> is currently borrowing <code>${name}</code>, you can't modify <code>${name}</code> at the same time. Finish reading <code>${bName}</code> first, or pass <code>${name}</code> to a function with <code>&amp;</code>.`
          );
        }
      }
    }

    function getVar(env, name, line) {
      const b = getBinding(env, name);
      if (!b) {
        const similar = findSimilarVar(env, name);
        const doc = similar
          ? `Variable names are <strong>case-sensitive</strong>! You defined <code>${similar}</code>, not <code>${name}</code>. Fix the capitalization so they match.`
          : `You tried to read <code>${name}</code> before putting a value into it. Assign it first (e.g. <code>${name} = ...;</code>) — or if you're inside a class method, did you forget <code>$this-&gt;${name.slice(1)}</code>?`;
        throw new HphpError(`error: undefined variable ${name} (assign it a value first)`, line, "compile", doc);
      }
      if (b.refTarget) return getVar(b.refTarget.env, b.refTarget.name, line);
      if (b.borrowedFrom) return getVar(env, b.borrowedFrom, line);
      return b.value;
    }

    function setVar(env, name, val, line, declaredType = null) {
      const b = getBinding(env, name);
      if (b && b.refTarget) {
        setVar(b.refTarget.env, b.refTarget.name, val, line);
        return;
      }
      checkBorrowConflict(env, name, line);
      if (!b) {
        const valType = hphpTypeOf(val);
        if (declaredType && !typeMatches(declaredType, val)) {
          throw new HphpError(`error: cannot initialize ${name} (type ${declaredType}) with ${valType}`, line, "compile",
            `You labeled box <code>${name}</code> as <code>${declaredType}</code>, so you can't put a <code>${valType}</code> inside it! Match the value to the type (or change the type annotation).`);
        }
        const pinned = declaredType || (valType === "null" ? "mixed" : valType);
        env.vars.set(name, { value: cloneValue(val), pinnedType: pinned });
      } else {
        const valType = hphpTypeOf(val);
        if (b.pinnedType && b.pinnedType !== "mixed" && !typeMatches(b.pinnedType, val)) {
          throw new HphpError(`error: cannot assign ${valType} to ${b.pinnedType}`, line, "compile",
            `Once <code>${name}</code> holds a <code>${b.pinnedType}</code>, HolyPHP keeps it safe from accidental type changes! Use a <code>${b.pinnedType}</code> value, create a new variable, or declare <code>${name}: mixed = ...;</code> if you truly want mixed types.`);
        }
        b.value = cloneValue(val);
      }
    }

    function formatVarDump(val, indent = "") {
      if (val === null) return indent + "NULL";
      if (typeof val === "boolean") return `${indent}bool(${val ? "true" : "false"})`;
      if (typeof val === "string") return `${indent}string(${val.length}) "${val}"`;
      if (val && val.__hphpType === "float") return `${indent}float(${val.value})`;
      if (typeof val === "number") return `${indent}int(${val})`;
      if (val && val.__hphpType === "array") {
        let out = `${indent}array(${val.map.size}) {\n`;
        for (const [k, v] of val.map.entries()) {
          const ks = typeof k === "string" ? `"${k}"` : k;
          out += `${indent}  [${ks}]=>\n${formatVarDump(v, indent + "  ")}\n`;
        }
        return out + `${indent}}`;
      }
      if (val && val.__hphpType === "object") {
        let out = `${indent}object(${val.className}) {\n`;
        for (const [k, v] of val.props.entries()) {
          out += `${indent}  ["${k}"]=>\n${formatVarDump(v.value, indent + "  ")}\n`;
        }
        return out + `${indent}}`;
      }
      return indent + String(val);
    }

    function formatPrintR(val, indent = "") {
      if (val && val.__hphpType === "array") {
        let out = "Array\n" + indent + "(\n";
        for (const [k, v] of val.map.entries()) {
          out += `${indent}    [${k}] => ${formatPrintR(v, indent + "        ")}\n`;
        }
        return out + indent + ")";
      }
      return toDisplayString(val);
    }

    function formatPrintf(fmt, args) {
      let idx = 0;
      return fmt.replace(/%(0?\d*)?(?:\.(\d+))?([dfs%])/g, (_, width, prec, spec) => {
        if (spec === "%") return "%";
        const a = args[idx++];
        let s = "";
        if (spec === "d") s = String(Math.trunc(toNumber(a)));
        else if (spec === "f") s = toNumber(a).toFixed(prec !== undefined ? Number(prec) : 6);
        else if (spec === "s") s = toDisplayString(a);
        if (width) {
          const padChar = width.startsWith("0") ? "0" : " ";
          const target = parseInt(width, 10);
          while (s.length < target) s = padChar + s;
        }
        return s;
      });
    }

    const builtins = {
      count: (a) => (a && a.__hphpType === "array" ? a.map.size : 0),
      strlen: (s) => toDisplayString(s).length,
      strtoupper: (s) => toDisplayString(s).toUpperCase(),
      strtolower: (s) => toDisplayString(s).toLowerCase(),
      trim: (s) => toDisplayString(s).trim(),
      str_contains: (h, n) => toDisplayString(h).includes(toDisplayString(n)),
      str_replace: (find, rep, subj) => toDisplayString(subj).split(toDisplayString(find)).join(toDisplayString(rep)),
      substr: (s, start, len) => {
        const str = toDisplayString(s);
        return len === undefined ? str.slice(toNumber(start)) : str.slice(toNumber(start), toNumber(start) + toNumber(len));
      },
      intval: (v) => Math.trunc(toNumber(v)),
      floatval: (v) => makeFloat(toNumber(v)),
      strval: (v) => toDisplayString(v),
      gettype: (v) => {
        const t = hphpTypeOf(v);
        if (t === "int") return "integer";
        if (t === "float") return "double";
        if (t === "bool") return "boolean";
        if (t === "null") return "NULL";
        return t;
      },
      is_int: (v) => hphpTypeOf(v) === "int",
      is_float: (v) => hphpTypeOf(v) === "float",
      is_string: (v) => hphpTypeOf(v) === "string",
      is_bool: (v) => hphpTypeOf(v) === "bool",
      is_array: (v) => hphpTypeOf(v) === "array",
      is_null: (v) => v === null,
      abs: (v) => { const n = toNumber(v); return hphpTypeOf(v) === "float" ? makeFloat(Math.abs(n)) : Math.abs(n); },
      min: (...args) => Math.min(...args.map(toNumber)),
      max: (...args) => Math.max(...args.map(toNumber)),
      round: (v, p = 0) => { const f = Math.pow(10, toNumber(p)); return makeFloat(Math.round(toNumber(v) * f) / f); },
      floor: (v) => Math.floor(toNumber(v)),
      ceil: (v) => Math.ceil(toNumber(v)),
      intdiv: (a, b) => {
        const bv = Math.trunc(toNumber(b));
        if (bv === 0) throw new HphpError("error: Uncaught exception: Division by zero", 1, "runtime");
        return Math.trunc(Math.trunc(toNumber(a)) / bv);
      },
      implode: (sep, arr) => (arr && arr.__hphpType === "array" ? [...arr.map.values()].map(toDisplayString).join(toDisplayString(sep)) : ""),
      explode: (sep, str) => {
        const parts = toDisplayString(str).split(toDisplayString(sep));
        const a = makeArray();
        parts.forEach((p, idx) => { a.map.set(idx, p); a.nextIdx = idx + 1; });
        return a;
      },
      range: (start, end) => {
        const a = makeArray();
        const s = Math.trunc(toNumber(start)), e = Math.trunc(toNumber(end));
        const step = s <= e ? 1 : -1;
        for (let x = s; step > 0 ? x <= e : x >= e; x += step) { a.map.set(a.nextIdx++, x); }
        return a;
      },
      sprintf: (fmt, ...args) => formatPrintf(toDisplayString(fmt), args),
      printf: (fmt, ...args) => { output.push(formatPrintf(toDisplayString(fmt), args)); return 0; },
      var_dump: (...args) => { args.forEach(a => output.push(formatVarDump(a) + "\n")); return null; },
      print_r: (a) => { output.push(formatPrintR(a) + "\n"); return true; },
    };

    function evalDString(raw, env, line) {
      let out = "";
      let i = 0;
      while (i < raw.length) {
        if (raw[i] === "\\" && i + 1 < raw.length) {
          const nxt = raw[i + 1];
          if (nxt === "n") out += "\n";
          else if (nxt === "t") out += "\t";
          else if (nxt === "r") out += "\r";
          else out += nxt;
          i += 2;
          continue;
        }
        if (raw[i] === "{" && raw[i + 1] === "$") {
          const close = raw.indexOf("}", i + 2);
          if (close !== -1) {
            const innerSrc = raw.slice(i + 1, close);
            try {
              const innerAst = parse(tokenize(innerSrc));
              if (innerAst.body.length && innerAst.body[0].type === "ExprStmt") {
                out += toDisplayString(evalExpr(innerAst.body[0].expr, env));
                i = close + 1;
                continue;
              }
            } catch (err) {
              if (err instanceof HphpError) err.line = line;
              throw err;
            }
          }
        }
        out += raw[i++];
      }
      return out;
    }

    function callMethod(obj, methodName, args, line, callerClass = null) {
      let cls = classes.get(obj.className);
      while (cls) {
        const m = cls.methods.find(fn => fn.name === methodName);
        if (m) {
          if (m.visibility === "private" && callerClass !== cls.name) {
            throw new HphpError(`error: cannot call private method ${cls.name}::${methodName}()`, line, "compile",
              `<code>${methodName}()</code> is marked <code>private</code>, so only code inside <code>${cls.name}</code> can call it. Change it to <code>pub function</code> if callers outside the class need it.`);
          }
          const fnEnv = createEnv(null);
          fnEnv.vars.set("$this", { value: obj, pinnedType: obj.className });
          fnEnv.currentClass = cls.name;
          bindParams(m, args, fnEnv, null, line);
          return runFunctionBody(m, fnEnv);
        }
        cls = cls.parent ? classes.get(cls.parent) : null;
      }
      throw new HphpError(`error: undefined method ${obj.className}::${methodName}()`, line, "compile",
        `Class <code>${obj.className}</code> has no method named <code>${methodName}</code>. Check the spelling.`);
    }

    function bindParams(fn, argNodesOrVals, fnEnv, callerEnv, line) {
      for (let idx = 0; idx < fn.params.length; idx++) {
        const p = fn.params[idx];
        if (idx < argNodesOrVals.length) {
          const item = argNodesOrVals[idx];
          if (p.byRef) {
            if (!callerEnv || !item.astNode || item.astNode.type !== "Var") {
              throw new HphpError(`error: argument ${idx + 1} to ${fn.name}() must be a variable (passed by reference)`, line, "compile",
                `Parameters with <code>&amp;</code> modify the caller's variable directly, so pass a variable like <code>$score</code> (not a raw number like <code>10</code>).`);
            }
            const curVal = getVar(callerEnv, item.astNode.name, line);
            if (p.paramType && !typeMatches(p.paramType, curVal)) {
              throw new HphpError(`error: argument ${idx + 1} to ${fn.name}(): expected ${p.paramType}, got ${hphpTypeOf(curVal)}`, line, "compile",
                `<code>${fn.name}()</code> expects a <code>${p.paramType}</code> for <code>${p.name}</code>, but you passed a <code>${hphpTypeOf(curVal)}</code>.`);
            }
            fnEnv.vars.set(p.name, { refTarget: { env: callerEnv, name: item.astNode.name } });
          } else {
            const val = item.value;
            if (p.paramType && !typeMatches(p.paramType, val)) {
              throw new HphpError(`error: argument ${idx + 1} to ${fn.name}(): expected ${p.paramType}, got ${hphpTypeOf(val)}`, line, "compile",
                `<code>${fn.name}()</code> expects a <code>${p.paramType}</code> for parameter <code>${p.name}</code>, but got <code>${hphpTypeOf(val)}</code>. Convert it or pass the right type!`);
            }
            fnEnv.vars.set(p.name, { value: cloneValue(val), pinnedType: p.paramType || hphpTypeOf(val) });
          }
        } else if (p.defaultExpr) {
          const defVal = evalExpr(p.defaultExpr, fnEnv);
          fnEnv.vars.set(p.name, { value: cloneValue(defVal), pinnedType: p.paramType || hphpTypeOf(defVal) });
        } else {
          throw new HphpError(`error: missing required argument ${idx + 1} (${p.name}) for ${fn.name}()`, line, "compile",
            `<code>${fn.name}()</code> needs ${fn.params.length} argument(s), and you forgot <code>${p.name}</code>.`);
        }
      }
    }

    function runFunctionBody(fn, fnEnv) {
      try {
        execBlock(fn.body, fnEnv);
      } catch (sig) {
        if (sig instanceof ReturnSignal) {
          if (fn.returnType && fn.returnType !== "void" && !typeMatches(fn.returnType, sig.value)) {
            throw new HphpError(`error: ${fn.name}() must return ${fn.returnType}, got ${hphpTypeOf(sig.value)}`, fn.line, "compile",
              `Your function signature promises to return <code>${fn.returnType}</code>, but the <code>return</code> statement returned a <code>${hphpTypeOf(sig.value)}</code>.`);
          }
          return sig.value;
        }
        throw sig;
      }
      if (fn.returnType === "int") return 0;
      if (fn.returnType === "float") return makeFloat(0);
      if (fn.returnType === "string") return "";
      if (fn.returnType === "bool") return false;
      return null;
    }

    function evalExpr(node, env) {
      tick(node.line || 1);
      switch (node.type) {
        case "Literal": return node.value;
        case "DString": return evalDString(node.raw, env, node.line);
        case "SString": {
          if (/\{\$[A-Za-z_]/.test(node.raw)) {
            tips.push("Heads up: single quotes ('...') treat {$var} as plain text! Switch to double quotes (\"...\") if you want HolyPHP to insert the variable's value.");
          }
          return node.raw;
        }
        case "Var": return getVar(env, node.name, node.line);
        case "Ident": {
          throw new HphpError(`error: undefined identifier '${node.name}'`, node.line, "compile",
            `Did you forget a <code>$</code> in front of a variable (<code>$${node.name}</code>) or quotes around text (<code>"${node.name}"</code>)?`);
        }
        case "ArrayLit": {
          const arr = makeArray();
          for (const item of node.items) {
            const val = evalExpr(item.value, env);
            if (item.key !== null) {
              const k = unwrapVal(evalExpr(item.key, env));
              arr.map.set(k, cloneValue(val));
              if (typeof k === "number" && Number.isInteger(k) && k >= arr.nextIdx) arr.nextIdx = k + 1;
            } else {
              arr.map.set(arr.nextIdx++, cloneValue(val));
            }
          }
          return arr;
        }
        case "NewExpr": {
          const cls = classes.get(node.className);
          if (!cls) throw new HphpError(`error: unknown class '${node.className}'`, node.line, "compile",
            `There is no class named <code>${node.className}</code>. Check the spelling and make sure the <code>class ${node.className}</code> definition is above.`);
          const obj = { __hphpType: "object", className: cls.name, props: new Map() };
          // collect props from parent chain
          const chain = [];
          let cur = cls;
          while (cur) { chain.unshift(cur); cur = cur.parent ? classes.get(cur.parent) : null; }
          for (const c of chain) {
            for (const p of c.props) {
              const val = p.defaultExpr ? evalExpr(p.defaultExpr, env) : null;
              obj.props.set(p.name, { value: val, visibility: p.visibility, owner: c.name, propType: p.propType });
            }
          }
          const evalArgs = node.args.map(a => ({ astNode: a, value: evalExpr(a, env) }));
          // call __construct if defined on class or parent
          let ctorOwner = cls;
          while (ctorOwner && !ctorOwner.methods.find(m => m.name === "__construct")) {
            ctorOwner = ctorOwner.parent ? classes.get(ctorOwner.parent) : null;
          }
          if (ctorOwner) {
            callMethod(obj, "__construct", evalArgs, node.line, cls.name);
          }
          return obj;
        }
        case "PropAccess": {
          const obj = evalExpr(node.object, env);
          if (!obj || obj.__hphpType !== "object") {
            throw new HphpError(`error: cannot access property '${node.prop}' on ${hphpTypeOf(obj)}`, node.line, "runtime");
          }
          const p = obj.props.get(node.prop);
          if (!p) {
            throw new HphpError(`error: undefined property ${obj.className}::$${node.prop}`, node.line, "compile",
              `<code>${obj.className}</code> has no property named <code>$${node.prop}</code>. Check the property names in the class definition.`);
          }
          if (p.visibility === "private" && env.currentClass !== p.owner) {
            throw new HphpError(`error: cannot access private property ${p.owner}::$${node.prop}`, node.line, "compile",
              `<code>$${node.prop}</code> is <code>private</code> — only methods inside <code>${p.owner}</code> can read or change it directly. Use a public getter method or mark it <code>pub</code>.`);
          }
          return p.value;
        }
        case "MethodCall": {
          const obj = evalExpr(node.object, env);
          if (!obj || obj.__hphpType !== "object") {
            throw new HphpError(`error: cannot call method '${node.method}()' on ${hphpTypeOf(obj)}`, node.line, "runtime");
          }
          const evalArgs = node.args.map(a => ({ astNode: a, value: evalExpr(a, env) }));
          return callMethod(obj, node.method, evalArgs, node.line, env.currentClass || null);
        }
        case "Index": {
          const target = evalExpr(node.object, env);
          const idx = unwrapVal(evalExpr(node.index, env));
          if (target && target.__hphpType === "array") {
            if (!target.map.has(idx)) {
              const size = target.map.size;
              throw new HphpError("error: Uncaught exception: Array index out of bounds", node.line, "runtime",
                typeof idx === "number"
                  ? `Arrays start counting at <strong>0</strong>! This array has <code>${size}</code> item(s), so valid indexes are <code>0</code> through <code>${Math.max(0, size - 1)}</code> — index <code>${idx}</code> is past the end.`
                  : `Key <code>"${idx}"</code> does not exist in this array. Check the exact key spelling.`);
            }
            return target.map.get(idx);
          }
          if (typeof target === "string") {
            const n = Math.trunc(toNumber(idx));
            if (n < 0 || n >= target.length) throw new HphpError("error: Uncaught exception: String index out of bounds", node.line, "runtime");
            return target[n];
          }
          throw new HphpError(`error: cannot index into ${hphpTypeOf(target)}`, node.line, "runtime");
        }
        case "Call": {
          if (node.callee.type !== "Ident") throw new HphpError("error: expression is not callable", node.line, "compile");
          const fnName = node.callee.name;
          if (fnName === "array_push" && node.args.length >= 2 && node.args[0].type === "Var") {
            const arr = getVar(env, node.args[0].name, node.line);
            if (!arr || arr.__hphpType !== "array") throw new HphpError("error: array_push expects an array", node.line, "runtime");
            for (let k = 1; k < node.args.length; k++) {
              arr.map.set(arr.nextIdx++, cloneValue(evalExpr(node.args[k], env)));
            }
            return arr.map.size;
          }
          if (fnName === "array_pop" && node.args.length === 1 && node.args[0].type === "Var") {
            const arr = getVar(env, node.args[0].name, node.line);
            if (!arr || arr.__hphpType !== "array" || arr.map.size === 0) return null;
            const lastKey = [...arr.map.keys()].pop();
            const val = arr.map.get(lastKey);
            arr.map.delete(lastKey);
            return val;
          }
          if (fnName === "sort" && node.args.length === 1 && node.args[0].type === "Var") {
            const arr = getVar(env, node.args[0].name, node.line);
            if (!arr || arr.__hphpType !== "array") return false;
            const vals = [...arr.map.values()].sort((a, b) => {
              const ua = unwrapVal(a), ub = unwrapVal(b);
              return typeof ua === "number" && typeof ub === "number" ? ua - ub : String(ua).localeCompare(String(ub));
            });
            arr.map.clear();
            vals.forEach((v, idx) => arr.map.set(idx, v));
            arr.nextIdx = vals.length;
            return true;
          }
          if (functions.has(fnName)) {
            const fn = functions.get(fnName);
            const evalArgs = node.args.map(a => ({
              astNode: a,
              value: a.type === "Var" && fn.params.some(p => p.byRef) ? null : evalExpr(a, env)
            }));
            // evaluate non-byRef args properly
            for (let k = 0; k < evalArgs.length; k++) {
              if (!fn.params[k] || !fn.params[k].byRef) {
                if (evalArgs[k].value === null && node.args[k].type === "Var") {
                  evalArgs[k].value = evalExpr(node.args[k], env);
                }
              }
            }
            const fnEnv = createEnv(null);
            bindParams(fn, evalArgs, fnEnv, env, node.line);
            return runFunctionBody(fn, fnEnv);
          }
          if (Object.prototype.hasOwnProperty.call(builtins, fnName)) {
            const vals = node.args.map(a => evalExpr(a, env));
            return builtins[fnName](...vals);
          }
          throw new HphpError(`error: undefined function '${fnName}()'`, node.line, "compile",
            `There is no function named <code>${fnName}</code>. Check the spelling or make sure you defined <code>function ${fnName}(...)</code>.`);
        }
        case "Unary": {
          const v = evalExpr(node.arg, env);
          if (node.op === "!") return !isTruthy(v);
          if (node.op === "-") return hphpTypeOf(v) === "float" ? makeFloat(-toNumber(v)) : -toNumber(v);
          if (node.op === "+") return toNumber(v);
          return v;
        }
        case "Postfix": {
          const cur = evalExpr(node.target, env);
          const nextVal = node.op === "++" ? toNumber(cur) + 1 : toNumber(cur) - 1;
          assignTarget(node.target, nextVal, env, node.line);
          return cur;
        }
        case "Binary": {
          if (node.op === "&&") return isTruthy(evalExpr(node.left, env)) && isTruthy(evalExpr(node.right, env));
          if (node.op === "||") return isTruthy(evalExpr(node.left, env)) || isTruthy(evalExpr(node.right, env));
          if (node.op === "??") {
            const l = evalExpr(node.left, env);
            return l !== null && l !== undefined ? l : evalExpr(node.right, env);
          }
          const l = evalExpr(node.left, env);
          const r = evalExpr(node.right, env);
          const lu = unwrapVal(l), ru = unwrapVal(r);
          const isFloatOp = hphpTypeOf(l) === "float" || hphpTypeOf(r) === "float";
          switch (node.op) {
            case ".": return toDisplayString(l) + toDisplayString(r);
            case "+":
              if (typeof l === "string" || typeof r === "string") return toDisplayString(l) + toDisplayString(r);
              return isFloatOp ? makeFloat(toNumber(l) + toNumber(r)) : toNumber(l) + toNumber(r);
            case "-": return isFloatOp ? makeFloat(toNumber(l) - toNumber(r)) : toNumber(l) - toNumber(r);
            case "*": return isFloatOp ? makeFloat(toNumber(l) * toNumber(r)) : toNumber(l) * toNumber(r);
            case "/":
              if (toNumber(r) === 0) {
                throw new HphpError("error: Uncaught exception: Division by zero", node.line, "runtime",
                  "You divided by <code>0</code>! Always check that the divisor isn't zero before dividing.");
              }
              return makeFloat(toNumber(l) / toNumber(r));
            case "%":
              if (toNumber(r) === 0) throw new HphpError("error: Uncaught exception: Division by zero", node.line, "runtime");
              return Math.trunc(toNumber(l)) % Math.trunc(toNumber(r));
            case "**": return isFloatOp ? makeFloat(Math.pow(toNumber(l), toNumber(r))) : Math.pow(toNumber(l), toNumber(r));
            case "===": return hphpTypeOf(l) === hphpTypeOf(r) && lu === ru;
            case "!==": return !(hphpTypeOf(l) === hphpTypeOf(r) && lu === ru);
            case "==": return lu == ru; // eslint-disable-line eqeqeq
            case "!=": return lu != ru; // eslint-disable-line eqeqeq
            case "<": return lu < ru;
            case ">": return lu > ru;
            case "<=": return lu <= ru;
            case ">=": return lu >= ru;
            case "<=>": return lu < ru ? -1 : lu > ru ? 1 : 0;
          }
          return null;
        }
        case "Ternary": return isTruthy(evalExpr(node.cond, env)) ? evalExpr(node.thenExpr, env) : evalExpr(node.elseExpr, env);
        case "Match": {
          const subj = evalExpr(node.subject, env);
          for (const arm of node.arms) {
            if (arm.isDefault) return evalExpr(arm.result, env);
            for (const pat of arm.patterns) {
              const pv = evalExpr(pat, env);
              if (hphpTypeOf(subj) === hphpTypeOf(pv) && unwrapVal(subj) === unwrapVal(pv)) {
                return evalExpr(arm.result, env);
              }
            }
          }
          throw new HphpError("error: Uncaught exception: Unhandled match value", node.line, "runtime",
            "None of the <code>match</code> arms matched! Add a <code>default =&gt; ...</code> (or <code>_ =&gt; ...</code>) fallback arm.");
        }
        case "Assign": {
          let newVal;
          const rVal = evalExpr(node.right, env);
          if (node.op === "=") {
            newVal = rVal;
          } else {
            const cur = evalExpr(node.left, env);
            if (node.op === ".=") {
              if (hphpTypeOf(cur) !== "string") {
                throw new HphpError(`error: cannot use .= on ${hphpTypeOf(cur)}`, node.line, "compile",
                  "<code>.=</code> appends text onto a <code>string</code> variable.");
              }
              newVal = cur + toDisplayString(rVal);
            } else if (node.op === "+=") {
              newVal = hphpTypeOf(cur) === "float" || hphpTypeOf(rVal) === "float" ? makeFloat(toNumber(cur) + toNumber(rVal)) : toNumber(cur) + toNumber(rVal);
            } else if (node.op === "-=") {
              newVal = hphpTypeOf(cur) === "float" || hphpTypeOf(rVal) === "float" ? makeFloat(toNumber(cur) - toNumber(rVal)) : toNumber(cur) - toNumber(rVal);
            } else if (node.op === "*=") {
              newVal = hphpTypeOf(cur) === "float" || hphpTypeOf(rVal) === "float" ? makeFloat(toNumber(cur) * toNumber(rVal)) : toNumber(cur) * toNumber(rVal);
            } else if (node.op === "/=") {
              if (toNumber(rVal) === 0) throw new HphpError("error: Uncaught exception: Division by zero", node.line, "runtime");
              newVal = hphpTypeOf(cur) === "int" ? Math.trunc(toNumber(cur) / toNumber(rVal)) : makeFloat(toNumber(cur) / toNumber(rVal));
            } else if (node.op === "%=") {
              newVal = Math.trunc(toNumber(cur)) % Math.trunc(toNumber(rVal));
            }
          }
          assignTarget(node.left, newVal, env, node.line);
          return newVal;
        }
      }
      return null;
    }

    function assignTarget(target, val, env, line) {
      if (target.type === "Var") {
        setVar(env, target.name, val, line);
        return;
      }
      if (target.type === "ArrayPushTarget") {
        const arr = evalExpr(target.object, env);
        if (!arr || arr.__hphpType !== "array") {
          throw new HphpError(`error: cannot append to ${hphpTypeOf(arr)}`, line, "runtime");
        }
        arr.map.set(arr.nextIdx++, cloneValue(val));
        return;
      }
      if (target.type === "Index") {
        const arr = evalExpr(target.object, env);
        const key = unwrapVal(evalExpr(target.index, env));
        if (!arr || arr.__hphpType !== "array") throw new HphpError(`error: cannot index into ${hphpTypeOf(arr)}`, line, "runtime");
        arr.map.set(key, cloneValue(val));
        if (typeof key === "number" && Number.isInteger(key) && key >= arr.nextIdx) arr.nextIdx = key + 1;
        return;
      }
      if (target.type === "PropAccess") {
        const obj = evalExpr(target.object, env);
        if (!obj || obj.__hphpType !== "object") throw new HphpError("error: cannot set property on non-object", line, "runtime");
        const p = obj.props.get(target.prop);
        if (!p) throw new HphpError(`error: undefined property ${obj.className}::$${target.prop}`, line, "compile");
        if (p.visibility === "private" && env.currentClass !== p.owner) {
          throw new HphpError(`error: cannot modify private property ${p.owner}::$${target.prop}`, line, "compile",
            `<code>$${target.prop}</code> is <code>private</code>. Update it through a public method on <code>${p.owner}</code> instead.`);
        }
        p.value = cloneValue(val);
        return;
      }
      throw new HphpError("error: invalid assignment target", line, "compile");
    }

    function checkConditionBool(val, node, line) {
      if (node.type === "Assign" && node.op === "=") {
        throw new HphpError(`error: if condition must be bool, got ${hphpTypeOf(val)}`, line, "compile",
          "Classic bug caught! Inside <code>if (...)</code> you used a single <code>=</code> (which <em>assigns</em> a value) instead of <code>===</code> (which <em>compares</em> two values).");
      }
      if (typeof val !== "boolean") {
        throw new HphpError(`error: if condition must be bool, got ${hphpTypeOf(val)}`, line, "compile",
          `An <code>if</code> condition must be <code>true</code> or <code>false</code> (a <code>bool</code>), but got <code>${hphpTypeOf(val)}</code>. Did you write <code>=</code> instead of <code>===</code>, or forget a comparison like <code>&gt; 0</code>?`);
      }
      return val;
    }

    function execStmt(stmt, env) {
      tick(stmt.line || 1);
      switch (stmt.type) {
        case "Echo": {
          const val = evalExpr(stmt.expr, env);
          output.push(toDisplayString(val) + (stmt.newline ? "\n" : ""));
          return;
        }
        case "TypedDecl": {
          const val = evalExpr(stmt.value, env);
          setVar(env, stmt.name, val, stmt.line, stmt.declaredType);
          return;
        }
        case "BorrowRef": {
          getVar(env, stmt.target, stmt.line); // verify target exists
          env.vars.set(stmt.name, { borrowedFrom: stmt.target });
          return;
        }
        case "ExprStmt":
          evalExpr(stmt.expr, env);
          return;
        case "If": {
          for (const br of stmt.branches) {
            const condVal = evalExpr(br.cond, env);
            if (checkConditionBool(condVal, br.cond, br.line)) {
              execBlock(br.body, env);
              return;
            }
          }
          if (stmt.elseBody) execBlock(stmt.elseBody, env);
          return;
        }
        case "While": {
          while (true) {
            const c = evalExpr(stmt.cond, env);
            if (!checkConditionBool(c, stmt.cond, stmt.line)) break;
            try { execBlock(stmt.body, env); }
            catch (sig) {
              if (sig instanceof BreakSignal) break;
              if (sig instanceof ContinueSignal) continue;
              throw sig;
            }
          }
          return;
        }
        case "For": {
          if (stmt.init) execStmt(stmt.init, env);
          while (true) {
            if (stmt.cond) {
              const c = evalExpr(stmt.cond, env);
              if (!checkConditionBool(c, stmt.cond, stmt.line)) break;
            }
            try { execBlock(stmt.body, env); }
            catch (sig) {
              if (sig instanceof BreakSignal) break;
              if (sig instanceof ContinueSignal) { /* fall through to step */ }
              else throw sig;
            }
            if (stmt.step) evalExpr(stmt.step, env);
          }
          return;
        }
        case "Foreach": {
          const iter = evalExpr(stmt.iterable, env);
          if (!iter || iter.__hphpType !== "array") {
            throw new HphpError(`error: foreach expects an array, got ${hphpTypeOf(iter)}`, stmt.line, "runtime");
          }
          const snapshot = [...iter.map.entries()];
          for (const [k, v] of snapshot) {
            if (stmt.keyVar) env.vars.set(stmt.keyVar, { value: k, pinnedType: "mixed" });
            env.vars.set(stmt.valVar, { value: cloneValue(v), pinnedType: "mixed" });
            try { execBlock(stmt.body, env); }
            catch (sig) {
              if (sig instanceof BreakSignal) break;
              if (sig instanceof ContinueSignal) continue;
              throw sig;
            }
          }
          return;
        }
        case "FunctionDecl":
          functions.set(stmt.name, stmt);
          return;
        case "ClassDecl":
          classes.set(stmt.name, stmt);
          return;
        case "Return":
          throw new ReturnSignal(stmt.expr ? evalExpr(stmt.expr, env) : null);
        case "Break":
          throw new BreakSignal();
        case "Continue":
          throw new ContinueSignal();
      }
    }

    function execBlock(stmts, env) {
      for (const s of stmts) execStmt(s, env);
    }

    // Hoist top-level function and class declarations so order is flexible
    for (const s of ast.body) {
      if (s.type === "FunctionDecl") functions.set(s.name, s);
      if (s.type === "ClassDecl") classes.set(s.name, s);
    }
    const rootEnv = createEnv(null);
    execBlock(ast.body, rootEnv);

    return {
      success: true,
      output: output.join(""),
      lines: output.join("").replace(/\n$/, "").split("\n").filter((_, idx, arr) => !(arr.length === 1 && arr[0] === "")),
      tips
    };
  }

  function runSandbox(source) {
    try {
      const tokens = tokenize(source);
      const ast = parse(tokens);
      return evaluate(ast);
    } catch (err) {
      if (err instanceof HphpError) {
        return {
          success: false,
          error: `Line ${err.line}: ${err.message}`,
          doctor: err.doctor || diagnoseError(err.message, source)
        };
      }
      return {
        success: false,
        error: String(err.message || err),
        doctor: diagnoseError(String(err.message || err), source)
      };
    }
  }

  /* =========================================================================
     2. Beginner Error Doctor (turns compiler errors into clear human advice)
     ========================================================================= */
  function diagnoseError(msg, code) {
    const m = String(msg || "");
    if (/unterminated string/i.test(m)) {
      return "You opened a text string with quotes (<code>\"</code> or <code>'</code>) and forgot to close it on the same line.";
    }
    if (/if condition must be bool/i.test(m)) {
      return "Inside <code>if (...)</code>, HolyPHP requires a <code>true</code>/<code>false</code> condition. Check if you wrote a single <code>=</code> (assignment) instead of <code>===</code> (comparison)!";
    }
    if (/cannot assign (\w+) to (\w+)/i.test(m) || /cannot initialize/i.test(m)) {
      return "HolyPHP protects your variables from accidental type mix-ups. Put a matching type into that box, or use <code>intval()</code> / <code>strval()</code> to convert it explicitly.";
    }
    if (/undefined variable/i.test(m)) {
      return "You used a variable before creating it — or made a spelling / capitalization typo (<code>$score</code> and <code>$Score</code> are two different variables!).";
    }
    if (/Array index out of bounds/i.test(m)) {
      return "Remember: array positions start at <strong>0</strong>, not 1! A 3-item array only has slots <code>0</code>, <code>1</code>, and <code>2</code>.";
    }
    if (/cannot mutate .* while .* borrow/i.test(m)) {
      return "That's HolyPHP's borrow checker protecting you! You can't change a variable while another reference is actively borrowing it.";
    }
    if (/expected '\}'/i.test(m)) {
      return "Every opening curly brace <code>{</code> needs a matching closing <code>}</code>.";
    }
    if (/Division by zero/i.test(m)) {
      return "Math rule: you can't divide by <code>0</code>! Guard it with <code>if ($divisor !== 0)</code>.";
    }
    if (/expected \w+, got \w+/i.test(m)) {
      return "You passed the wrong type of value to a function (like text where a number was expected). Check the function's parameter types.";
    }
    return "Read the line number in the error above and check the line right before it — most beginner bugs are a missing quote, brace, typo, or type mismatch.";
  }

  /* =========================================================================
     3. Quest Definitions, Bug Labs & Auto-Check Missions
     ========================================================================= */
  const QUESTS = {
    step1: {
      id: "step1",
      xp: 100,
      filename: "hello.hphp",
      starter: `echo "Hello, HolyPHP!";\necho "My coding adventure begins.";`,
      bugCode: `echo "Hello, HolyPHP!;\necho "Oops — I forgot a closing quote!";`,
      bugNote: "Notice line 1 is missing its closing double quote (\") before the semicolon! Click Run to see what happens, then add the missing quote.",
      hints: [
        "Use <code>echo \"...\";</code> to print a line of text. Each <code>echo</code> starts a new line automatically!",
        "Add a second (or third) <code>echo</code> with your own name or hero title, like: <code>echo \"Hero: Ada\";</code>"
      ],
      solution: `echo "Hello, HolyPHP!";\necho "Hero: Ada";\necho "Ready to code!";`,
      check(res, code) {
        const checks = [];
        if (!res.success) return { pass: false, checks: ["Fix the error so your program runs cleanly first."] };
        const lines = res.lines;
        const echoCount = (code.match(/\becho\b/g) || []).length;
        const changed = code.trim() !== this.starter.trim();
        checks.push({ ok: lines.length >= 2, text: "Prints at least 2 lines of output" });
        checks.push({ ok: echoCount >= 2, text: "Uses at least two echo statements" });
        checks.push({ ok: changed, text: "Personalized the message (changed from starter text)" });
        return { pass: checks.every(c => c.ok), checks };
      }
    },
    step2: {
      id: "step2",
      xp: 120,
      filename: "variables.hphp",
      starter: `$hero = "Ada";\n$level = 1;\n$gold = 50;\n\n// Level up!\n$level = $level + 1;\n\necho "Hero: {$hero}";\necho "Level: {$level} | Gold: {$gold}";`,
      bugCode: `$hero = "Ada";\n$score = 100;\n\n// Bug 1: single quotes don't expand {$hero}!\necho 'Welcome, {$hero}!';\n\n// Bug 2: capital S typo!\necho "Score: {$Score}";`,
      bugNote: "Two classic beginner bugs at once: single quotes ('...') print {$hero} literally, and $Score has a capital S instead of $score. Run it, read the doctor tip, and fix both!",
      hints: [
        "Create three variables starting with <code>$</code>, like <code>$hero</code>, <code>$level</code>, and <code>$gold</code>.",
        "Update one variable (e.g. <code>$gold = $gold + 25;</code>) and print them using double quotes and <code>{$variable}</code> interpolation."
      ],
      solution: `$hero = "Kai";\n$level = 3;\n$gold = 120;\n\n$level = $level + 1;\n$gold = $gold + 50;\n\necho "Hero: {$hero}";\necho "Level {$level} with {$gold} gold!";`,
      check(res, code) {
        if (!res.success) return { pass: false, checks: ["Fix the error so your code runs cleanly."] };
        const vars = new Set((code.match(/\$[A-Za-z_][A-Za-z0-9_]*/g) || []));
        const hasInterp = /"[^"]*\{\$[A-Za-z_][A-Za-z0-9_]*\}[^"]*"/.test(code);
        const reassigned = /\$[A-Za-z_][A-Za-z0-9_]*\s*(?:=|\+=|-=)/.test(code) && (code.match(/\$[A-Za-z_][A-Za-z0-9_]*\s*(?:\+=|-=|=)/g) || []).length >= 4;
        const checks = [
          { ok: vars.size >= 3, text: "Creates at least 3 variables ($...)" },
          { ok: reassigned, text: "Updates a variable's value after creating it" },
          { ok: hasInterp, text: "Uses {$variable} inside double quotes" },
          { ok: res.lines.length >= 2 && code.trim() !== this.starter.trim(), text: "Prints your own customized character sheet (2+ lines)" }
        ];
        return { pass: checks.every(c => c.ok), checks };
      }
    },
    step3: {
      id: "step3",
      xp: 120,
      filename: "shop.hphp",
      starter: `$item: string = "Health Potion";\n$price: float = 12.50;\n$qty: int = 3;\n$isMember: bool = true;\n\n$total = $price * $qty;\necho "Item: {$item}";\necho "Total: {$total} gold";\necho "Remainder of 10 % 3 = " . (10 % 3);`,
      bugCode: `// Bug: putting text into an int box!\n$qty: int = "3";\n$price: float = 10.0;\necho $qty * $price;`,
      bugNote: "Putting quotes around \"3\" makes it a string (text), not an int (number)! Click Run to see HolyPHP catch the type mismatch, then remove the quotes.",
      hints: [
        "Declare an explicit typed variable using <code>$qty: int = 4;</code> and a float price like <code>$price: float = 15.5;</code>.",
        "Multiply <code>$price * $qty</code>, subtract a discount (or add tax), and echo the final total!"
      ],
      solution: `$item: string = "Mana Potion";\n$price: float = 15.0;\n$qty: int = 4;\n$discount: float = 10.0;\n\n$total = ($price * $qty) - $discount;\necho "Bought {$qty}x {$item}";\necho "Final total: {$total} gold";`,
      check(res, code) {
        if (!res.success) return { pass: false, checks: ["Fix the error first so your shop calculator runs."] };
        const hasExplicitType = /\$[A-Za-z_]\w*\s*:\s*(?:int|float|string|bool)\s*=/.test(code);
        const hasMath = /[*+\-\/%]/.test(code);
        const checks = [
          { ok: hasExplicitType, text: "Uses at least one explicit type annotation (like $qty: int = ...)" },
          { ok: hasMath, text: "Performs a math calculation (+, -, *, /, or %)" },
          { ok: res.lines.length >= 2 && code.trim() !== this.starter.trim(), text: "Prints your own shop calculation (2+ lines)" }
        ];
        return { pass: checks.every(c => c.ok), checks };
      }
    },
    step4: {
      id: "step4",
      xp: 140,
      filename: "decisions.hphp",
      starter: `$level = 12;\n$hasKey = true;\n\nif ($level >= 10 && $hasKey) {\n    echo "Gate opens! Welcome to the dungeon.";\n} elseif ($level >= 10) {\n    echo "Strong enough, but you need the key!";\n} else {\n    echo "Train more before entering.";\n}\n\n$rank = "A";\n$reward = match ($rank) {\n    "S" => 500,\n    "A" => 250,\n    "B" => 100,\n    default => 25\n};\necho "Rank {$rank} reward: {$reward} gold";`,
      bugCode: `$hp = 50;\n\n// Classic bug: single = instead of === inside if!\nif ($hp = 0) {\n    echo "Game Over";\n} else {\n    echo "Still alive!";\n}`,
      bugNote: "Inside if ($hp = 0), a single = tries to SET $hp to 0 instead of COMPARING it! Run it to see HolyPHP catch this at compile time, then fix = to ===.",
      hints: [
        "Change <code>$level</code> or write your own <code>if / elseif / else</code> that prints different outcomes.",
        "Try testing <code>$score = 85;</code> with <code>if ($score >= 90)</code>, <code>elseif ($score >= 70)</code>, <code>else</code> — or add a new <code>match</code> arm!"
      ],
      solution: `$score = 88;\n\nif ($score >= 90) {\n    echo "Rank S — Legend!";\n} elseif ($score >= 75) {\n    echo "Rank A — Great job!";\n} else {\n    echo "Keep practicing!";\n}\n\n$day = "Sat";\n$mood = match ($day) {\n    "Sat", "Sun" => "Weekend coding!",\n    default => "Weekday hustle"\n};\necho $mood;`,
      check(res, code) {
        if (!res.success) return { pass: false, checks: ["Fix the error so your decision logic compiles and runs."] };
        const checks = [
          { ok: /\bif\s*\(/.test(code), text: "Uses an if statement" },
          { ok: /\belse\b|\belseif\b/.test(code), text: "Handles an alternative branch with else or elseif" },
          { ok: /===|!==|>=|<=|>|</.test(code), text: "Uses a comparison operator (===, >=, <, etc.)" },
          { ok: res.lines.length >= 1 && code.trim() !== this.starter.trim(), text: "Produces output from your own customized condition" }
        ];
        return { pass: checks.every(c => c.ok), checks };
      }
    },
    step5: {
      id: "step5",
      xp: 140,
      filename: "loops.hphp",
      starter: `// Print a countdown from 5 to 1\nfor ($i = 5; $i >= 1; $i--) {\n    echo "T-minus {$i}...";\n}\necho "Liftoff!";`,
      bugCode: `// Bug: off-by-one — stops at 4 instead of 5!\nfor ($i = 1; $i < 5; $i++) {\n    echo "Step {$i}";\n}`,
      bugNote: "Because the condition says $i < 5, the loop stops at 4! Change < to <= so it prints all 5 steps.",
      hints: [
        "Mission goal: print the even numbers <code>2</code>, <code>4</code>, <code>6</code>, <code>8</code>, <code>10</code> (or sum 1 to 10 = <code>55</code>).",
        "Start a <code>for</code> loop at <code>$n = 2</code>, keep going while <code>$n <= 10</code>, and step by <code>$n += 2</code>!"
      ],
      solution: `$total = 0;\nfor ($n = 2; $n <= 10; $n += 2) {\n    echo "Even: {$n}";\n    $total += $n;\n}\necho "Sum of evens: {$total}";`,
      check(res, code) {
        if (!res.success) return { pass: false, checks: ["Fix the error so your loop runs cleanly."] };
        const hasLoop = /\b(?:for|while)\s*\(/.test(code);
        const out = res.output;
        const hasEvens = ["2", "4", "6", "8", "10"].every(num => new RegExp("\\b" + num + "\\b").test(out));
        const hasSum55 = /\b55\b/.test(out);
        const checks = [
          { ok: hasLoop, text: "Uses a for or while loop" },
          { ok: res.lines.length >= 5 || hasSum55, text: "Repeats work across multiple iterations" },
          { ok: hasEvens || hasSum55, text: "Prints even numbers 2, 4, 6, 8, 10 (or computes sum 1..10 = 55)" }
        ];
        return { pass: checks.every(c => c.ok), checks };
      }
    },
    step6: {
      id: "step6",
      xp: 150,
      filename: "arrays.hphp",
      starter: `$bag = ["Sword", "Potion"];\n$bag[] = "Shield"; // append to the end\n\necho "Items in bag: " . count($bag);\necho "First item (index 0): {$bag[0]}";\n\nforeach ($bag as $item) {\n    echo "- {$item}";\n}\n\n// Associative map (key => value)\n$hero = ["name" => "Ada", "class" => "Mage"];\necho $hero["name"] . " is a " . $hero["class"];`,
      bugCode: `$fruits = ["apple", "banana", "cherry"];\n\n// Bug: arrays start at 0, so valid slots are 0, 1, 2!\necho $fruits[3];`,
      bugNote: "A 3-item array has indexes 0, 1, and 2 — index 3 is out of bounds! Run it to see the error, then change 3 to 2 (the last item).",
      hints: [
        "Create an array with at least 2 items, append another with <code>$list[] = \"...\";</code>, and print <code>count($list)</code>.",
        "Loop through every item with <code>foreach ($list as $item) { echo \"- {$item}\"; }</code>."
      ],
      solution: `$fruits = ["apple", "banana"];\n$fruits[] = "mango";\n$fruits[] = "kiwi";\n\necho "Count: " . count($fruits);\nforeach ($fruits as $fruit) {\n    echo "- {$fruit}";\n}`,
      check(res, code) {
        if (!res.success) return { pass: false, checks: ["Fix the error first."] };
        const checks = [
          { ok: /\[[^\]]+\]/.test(code), text: "Creates an array with [...]" },
          { ok: /\[\]\s*=/.test(code) || /array_push\s*\(/.test(code), text: "Appends an item with $arr[] = ... or array_push()" },
          { ok: /\bcount\s*\(/.test(code), text: "Prints the array size using count()" },
          { ok: /\bforeach\s*\(/.test(code), text: "Loops over items with foreach" },
          { ok: res.lines.length >= 4 && code.trim() !== this.starter.trim(), text: "Prints your own list and its count" }
        ];
        return { pass: checks.every(c => c.ok), checks };
      }
    },
    step7: {
      id: "step7",
      xp: 160,
      filename: "functions.hphp",
      starter: `function greet(string $who): string {\n    return "Hello, {$who}!";\n}\n\nfunction double(int $n): int {\n    return $n * 2;\n}\n\necho greet("Ada");\necho "Double 6 = " . double(6);\necho "Double 21 = " . double(21);`,
      bugCode: `function add(int $a, int $b): int {\n    return $a + $b;\n}\n\n// Bug: passing text "3" where an int is required!\necho add("3", 4);`,
      bugNote: "HolyPHP checks function argument types before your program runs! Click Run to see the exact type error, then change \"3\" to 3.",
      hints: [
        "Define a function like <code>function calcDamage(int $attack, int $defense): int</code> that returns <code>$attack - $defense</code> (or your own typed function!).",
        "Don't forget the <code>return</code> keyword — and call your function at least twice with different numbers!"
      ],
      solution: `function calcDamage(int $attack, int $defense): int {\n    $dmg = $attack - $defense;\n    if ($dmg < 0) {\n        return 0;\n    }\n    return $dmg;\n}\n\necho "Hit 1: " . calcDamage(25, 10);\necho "Hit 2: " . calcDamage(8, 15);`,
      check(res, code) {
        if (!res.success) return { pass: false, checks: ["Fix the error so your function compiles and runs."] };
        const fnMatches = code.match(/function\s+([A-Za-z_]\w*)\s*\(/g) || [];
        const fnNameMatch = code.match(/function\s+([A-Za-z_]\w*)\s*\(/);
        const fnName = fnNameMatch ? fnNameMatch[1] : "";
        const callCount = fnName ? (code.match(new RegExp("\\b" + fnName + "\\s*\\(", "g")) || []).length - 1 : 0;
        const checks = [
          { ok: fnMatches.length >= 1, text: "Defines a function with function name(...)" },
          { ok: /\breturn\b/.test(code), text: "Returns a result with return" },
          { ok: callCount >= 2, text: `Calls your function (${fnName || "fn"}) at least twice` },
          { ok: res.lines.length >= 2 && code.trim() !== this.starter.trim(), text: "Prints the results of your own function calls" }
        ];
        return { pass: checks.every(c => c.ok), checks };
      }
    },
    step9: {
      id: "step9",
      xp: 180,
      filename: "classes.hphp",
      starter: `class Counter {\n    pub int $value;\n\n    pub function __construct(int $start) {\n        $this->value = $start;\n    }\n\n    pub function increment(): void {\n        $this->value += 1;\n    }\n}\n\n$c = new Counter(0);\n$c->increment();\n$c->increment();\necho "Count is: " . $c->value;`,
      bugCode: `class Hero {\n    pub string $name;\n    private int $hp;\n\n    pub function __construct(string $name, int $hp) {\n        $this->name = $name;\n        $this->hp = $hp;\n    }\n}\n\n$h = new Hero("Ada", 100);\n// Bug: $hp is private! Add a pub function getHp(): int or make $hp pub.\necho $h->hp;`,
      bugNote: "$hp is marked private, so outside code cannot read $h->hp directly. Add a pub function getHp(): int { return $this->hp; } method and call $h->getHp()!",
      hints: [
        "Add a new method to <code>Counter</code> (like <code>add(int $n)</code> or <code>reset()</code>) — OR build your own <code>Player</code> class with <code>takeDamage()</code>!",
        "Inside methods, always write <code>$this-&gt;value</code> (no extra <code>$</code> before <code>value</code>!)."
      ],
      solution: `class Player {\n    pub string $name;\n    pub int $hp;\n\n    pub function __construct(string $name, int $hp) {\n        $this->name = $name;\n        $this->hp = $hp;\n    }\n\n    pub function heal(int $amount): void {\n        $this->hp += $amount;\n    }\n}\n\n$p = new Player("Ada", 80);\n$p->heal(20);\necho "{$p->name} HP: {$p->hp}";`,
      check(res, code) {
        if (!res.success) return { pass: false, checks: ["Fix the error so your class compiles and runs."] };
        const checks = [
          { ok: /\bclass\s+[A-Z]\w*/.test(code), text: "Defines a class" },
          { ok: /__construct/.test(code), text: "Includes a __construct() constructor" },
          { ok: /\$this->/.test(code), text: "Uses $this-> to read or update a property" },
          { ok: /\bnew\s+[A-Z]\w*/.test(code), text: "Creates an object using new" },
          { ok: res.lines.length >= 1 && code.trim() !== this.starter.trim(), text: "Customized the class and printed its state" }
        ];
        return { pass: checks.every(c => c.ok), checks };
      }
    },
    step10: {
      id: "step10",
      xp: 200,
      filename: "borrowing.hphp",
      starter: `// Pass by mutable reference (&) so the function updates the real variable\nfunction heal(int &$hp, int $amount): void {\n    $hp += $amount;\n}\n\n$heroHp = 65;\nheal($heroHp, 25);\necho "HP after potion: {$heroHp}";`,
      bugCode: `// HolyPHP Borrow Checker in action!\n$gold = 100;\n$viewer = &$gold;   // $viewer borrows $gold\n$gold += 50;        // COMPILE ERROR: cannot mutate while borrowed!\necho $viewer;`,
      bugNote: "Watch HolyPHP's borrow checker stop a conflict BEFORE the program runs! Fix it by reading/echoing $viewer before mutating $gold (or removing the live borrow).",
      hints: [
        "Write a function with a by-reference parameter <code>int &amp;$value</code> (for example <code>function addBonus(int &amp;$score, int $bonus): void</code>).",
        "Call your function on a variable, then echo the updated variable to prove it changed!"
      ],
      solution: `function addBonus(int &$score, int $bonus): void {\n    $score += $bonus;\n}\n\n$score = 40;\naddBonus($score, 15);\naddBonus($score, 45);\necho "Final score: {$score}";`,
      check(res, code) {
        if (!res.success) return { pass: false, checks: ["Fix the error so your program compiles and runs."] };
        const checks = [
          { ok: /function\s+\w+\s*\([^)]*&\$/.test(code), text: "Defines a function with a &$reference parameter" },
          { ok: res.lines.length >= 1 && code.trim() !== this.starter.trim(), text: "Calls your function and prints the updated variable" }
        ];
        return { pass: checks.every(c => c.ok), checks };
      }
    }
  };

  /* Quest 8: 5-Puzzle Bug-Hunter Bootcamp */
  const BUG_PUZZLES = [
    {
      id: "bug1",
      title: "Bug 1: Case Typo",
      brief: "This score printer crashes with <code>undefined variable</code>. Spot the capitalization typo and print <code>Score: 42</code>.",
      broken: `$score = 42;\necho "Score: {$Score}";`,
      solution: `$score = 42;\necho "Score: {$score}";`,
      check(res) { return res.success && res.output.trim() === "Score: 42"; }
    },
    {
      id: "bug2",
      title: "Bug 2: Single Quotes",
      brief: "The greeting prints <code>Hello, {$name}!</code> literally instead of <code>Hello, Ada!</code>. Fix the quotes!",
      broken: `$name = "Ada";\necho 'Hello, {$name}!';`,
      solution: `$name = "Ada";\necho "Hello, {$name}!";`,
      check(res) { return res.success && res.output.trim() === "Hello, Ada!"; }
    },
    {
      id: "bug3",
      title: "Bug 3: = inside if",
      brief: "This door check uses <code>=</code> instead of <code>===</code>. Fix the condition so it prints <code>Access granted</code>.",
      broken: `$pin = 1234;\nif ($pin = 1234) {\n    echo "Access granted";\n}`,
      solution: `$pin = 1234;\nif ($pin === 1234) {\n    echo "Access granted";\n}`,
      check(res) { return res.success && res.output.trim() === "Access granted"; }
    },
    {
      id: "bug4",
      title: "Bug 4: Off-by-One Array",
      brief: "This tries to print the last item of a 3-item array, but crashes with <code>Array index out of bounds</code>. Fix the index to print <code>Shield</code>.",
      broken: `$gear = ["Sword", "Potion", "Shield"];\necho $gear[3];`,
      solution: `$gear = ["Sword", "Potion", "Shield"];\necho $gear[2];`,
      check(res) { return res.success && res.output.trim() === "Shield"; }
    },
    {
      id: "bug5",
      title: "Bug 5: Type Mismatch",
      brief: "<code>add()</code> expects two integers, not a string! Fix the call so it prints <code>15</code>.",
      broken: `function add(int $a, int $b): int {\n    return $a + $b;\n}\necho add("10", 5);`,
      solution: `function add(int $a, int $b): int {\n    return $a + $b;\n}\necho add(10, 5);`,
      check(res) { return res.success && res.output.trim() === "15"; }
    }
  ];

  /* =========================================================================
     4. Browser UI Wiring (only executes in DOM environment)
     ========================================================================= */
  const STORAGE_KEY = "hphp-quest-progress-v1";

  function loadProgress() {
    try {
      const raw = localStorage.getItem(STORAGE_KEY);
      if (raw) {
        const parsed = JSON.parse(raw);
        return {
          quests: Array.isArray(parsed.quests) ? parsed.quests : [],
          bugs: Array.isArray(parsed.bugs) ? parsed.bugs : [],
          quizzes: Array.isArray(parsed.quizzes) ? parsed.quizzes : [],
          xp: Number(parsed.xp) || 0,
          streak: Number(parsed.streak) || 0
        };
      }
    } catch (_) {}
    return { quests: [], bugs: [], quizzes: [], xp: 0, streak: 0 };
  }

  function saveProgress(p) {
    try { localStorage.setItem(STORAGE_KEY, JSON.stringify(p)); } catch (_) {}
  }

  function rankForXp(xp) {
    if (xp >= 1200) return "HolyPHP Master";
    if (xp >= 800) return "Memory Guardian";
    if (xp >= 500) return "Bug Hunter";
    if (xp >= 220) return "Code Scribe";
    return "Apprentice";
  }

  function initTutorialUI() {
    if (typeof document === "undefined") return;
    if (typeof window.CodeMirror !== "undefined" && typeof window.defineHolyPhpCodeMirrorMode === "function") {
      window.defineHolyPhpCodeMirrorMode(window.CodeMirror);
    }

    let progress = loadProgress();
    const editors = {};
    const hintStep = {};
    let activeBugIdx = 0;
    let bugEditor = null;
    let toastTimer = null;

    function showToast(title, body) {
      const el = document.getElementById("questToast");
      if (!el) return;
      el.innerHTML = `<strong>${title}</strong>${body}`;
      el.classList.add("show");
      clearTimeout(toastTimer);
      toastTimer = setTimeout(() => el.classList.remove("show"), 3600);
    }

    function updateHUD() {
      const totalQuests = 10;
      const cleared = progress.quests.length;
      const pct = Math.round((cleared / totalQuests) * 100);
      const bar = document.getElementById("hudBarFill");
      const countEl = document.getElementById("hudQuestCount");
      const xpEl = document.getElementById("hudXp");
      const rankEl = document.getElementById("hudRank");
      const bugsEl = document.getElementById("hudBugs");
      const rail = document.getElementById("railProgress");

      if (bar) bar.style.width = pct + "%";
      if (countEl) countEl.textContent = `${cleared} / ${totalQuests} quests (${pct}%)`;
      if (xpEl) xpEl.textContent = `${progress.xp} XP`;
      if (rankEl) rankEl.textContent = `★ ${rankForXp(progress.xp)}`;
      if (bugsEl) bugsEl.textContent = `🐛 ${progress.bugs.length}/5 bugs`;
      if (rail) rail.textContent = `${cleared} / ${totalQuests} quests cleared · ${progress.xp} XP`;

      // Update per-quest badges and sidebar checkmarks
      for (let i = 1; i <= 10; i++) {
        const sid = "step" + i;
        const done = progress.quests.includes(sid);
        const card = document.getElementById(sid);
        if (card) card.classList.toggle("quest-cleared", done);
        const statusEl = document.querySelector(`[data-quest-status="${sid}"]`);
        if (statusEl) {
          statusEl.textContent = done ? "✓ Cleared" : "Mission Open";
          statusEl.classList.toggle("done", done);
        }
        const badge = document.querySelector(`[data-quest-badge="${sid}"]`);
        if (badge) {
          badge.classList.toggle("is-done", done);
          badge.textContent = done ? "✓" : String(i).padStart(2, "0");
          const link = badge.closest(".guide-step-link");
          if (link) link.classList.toggle("is-cleared", done);
        }
      }

      // Update Bug-Hunter tabs
      BUG_PUZZLES.forEach((b, idx) => {
        const tab = document.querySelector(`[data-bug-tab="${idx}"]`);
        if (tab) tab.classList.toggle("solved", progress.bugs.includes(b.id));
      });
    }

    function awardQuest(questId, xp, label) {
      if (!progress.quests.includes(questId)) {
        progress.quests.push(questId);
        progress.xp += xp;
        progress.streak += 1;
        saveProgress(progress);
        updateHUD();
        showToast(`Quest Cleared! +${xp} XP`, `${label} complete — Rank: ${rankForXp(progress.xp)}`);
      }
    }

    function createCM(textarea, onRun) {
      if (typeof window.CodeMirror === "undefined") {
        return {
          getValue: () => textarea.value,
          setValue: (v) => { textarea.value = v; }
        };
      }
      return window.CodeMirror.fromTextArea(textarea, {
        mode: "hphp",
        theme: "material-darker",
        lineNumbers: true,
        matchBrackets: true,
        indentUnit: 4,
        tabSize: 4,
        lineWrapping: true,
        extraKeys: {
          "Ctrl-Enter": () => onRun(),
          "Cmd-Enter": () => onRun()
        }
      });
    }

    function renderRunResult(questId, res, modeLabel) {
      const outEl = document.getElementById(`out-${questId}`);
      const badgeEl = document.getElementById(`badge-${questId}`);
      const docEl = document.getElementById(`doc-${questId}`);
      if (!outEl) return;

      outEl.classList.remove("is-error", "is-muted");
      if (res.success) {
        outEl.textContent = res.output === "" ? "(program ran with no output)" : res.output;
        if (badgeEl) {
          badgeEl.textContent = modeLabel === "real" ? "Real hphp 2.4.0" : "Instant Sandbox";
          badgeEl.className = "output-badge " + (modeLabel === "real" ? "real" : "instant");
        }
        if (docEl) {
          if (res.tips && res.tips.length) {
            docEl.innerHTML = `<strong>💡 Friendly Tip:</strong> ${res.tips[0]}`;
            docEl.classList.add("show");
          } else {
            docEl.classList.remove("show");
          }
        }
      } else {
        outEl.textContent = res.error || "Unknown error";
        outEl.classList.add("is-error");
        if (badgeEl) {
          badgeEl.textContent = "Error Caught";
          badgeEl.className = "output-badge error";
        }
        if (docEl) {
          docEl.innerHTML = `<strong>🩺 Beginner Error Doctor:</strong> ${res.doctor || diagnoseError(res.error, "")}`;
          docEl.classList.add("show");
        }
      }
    }

    async function runOnRealCompiler(questId, filename, code, btn) {
      const outEl = document.getElementById(`out-${questId}`);
      const badgeEl = document.getElementById(`badge-${questId}`);
      if (btn) btn.disabled = true;
      if (outEl) { outEl.classList.remove("is-error"); outEl.classList.add("is-muted"); outEl.textContent = "Compiling with real HolyPHP 2.4.0 server..."; }
      try {
        const resp = await fetch("/api/run", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ code, filename })
        });
        const data = await resp.json().catch(() => null);
        if (resp.status === 429) {
          const fallback = runSandbox(code);
          renderRunResult(questId, fallback, "instant");
          const docEl = document.getElementById(`doc-${questId}`);
          if (docEl) {
            docEl.innerHTML = "<strong>⚡ Server busy (rate limit):</strong> The real compiler allows a few compiles per minute per visitor, so we ran your code in the Instant Sandbox instead! Try the real compiler again in a minute.";
            docEl.classList.add("show");
          }
          return;
        }
        if (data && data.success) {
          renderRunResult(questId, { success: true, output: data.output || "", tips: [] }, "real");
        } else {
          const errText = (data && data.error) ? data.error : `Server returned HTTP ${resp.status}`;
          renderRunResult(questId, { success: false, error: errText, doctor: diagnoseError(errText, code) }, "real");
        }
      } catch (e) {
        const fallback = runSandbox(code);
        renderRunResult(questId, fallback, "instant");
        if (badgeEl) badgeEl.textContent = "Instant Sandbox (offline)";
      } finally {
        if (btn) btn.disabled = false;
      }
    }

    // Wire standard quest editors (step1..step7, step9, step10)
    Object.values(QUESTS).forEach(q => {
      const ta = document.getElementById(`ed-${q.id}`);
      if (!ta) return;
      const runNow = () => {
        const code = editors[q.id].getValue();
        const res = runSandbox(code);
        renderRunResult(q.id, res, "instant");
        return { res, code };
      };
      editors[q.id] = createCM(ta, runNow);

      const bind = (sel, fn) => { const el = document.querySelector(sel); if (el) el.addEventListener("click", fn); };
      bind(`[data-action="run"][data-quest="${q.id}"]`, () => {
        const vEl = document.getElementById(`verdict-${q.id}`);
        if (vEl) vEl.classList.remove("show");
        runNow();
      });

      bind(`[data-action="check"][data-quest="${q.id}"]`, () => {
        const { res, code } = runNow();
        const verdict = q.check(res, code);
        const vEl = document.getElementById(`verdict-${q.id}`);
        if (vEl) {
          const items = verdict.checks.map(c =>
            typeof c === "string"
              ? `<li>⬜ ${c}</li>`
              : `<li>${c.ok ? "✅" : "⬜"} ${c.text}</li>`
          ).join("");
          vEl.className = "mission-verdict show " + (verdict.pass ? "pass" : "fail");
          vEl.innerHTML = verdict.pass
            ? `<strong>🎉 Mission Accomplished!</strong> Great work — every check passed!<ul>${items}</ul>`
            : `<strong>Almost there! Check what's left:</strong><ul>${items}</ul>`;
        }
        if (verdict.pass) awardQuest(q.id, q.xp, q.filename);
      });

      bind(`[data-action="bug"][data-quest="${q.id}"]`, () => {
        editors[q.id].setValue(q.bugCode);
        const hintEl = document.getElementById(`hint-${q.id}`);
        if (hintEl) {
          hintEl.innerHTML = `<strong>🐛 Bug Loaded!</strong> ${q.bugNote}`;
          hintEl.classList.add("show");
        }
        const vEl = document.getElementById(`verdict-${q.id}`);
        if (vEl) vEl.classList.remove("show");
        runNow();
      });

      bind(`[data-action="real"][data-quest="${q.id}"]`, (ev) => {
        runOnRealCompiler(q.id, q.filename, editors[q.id].getValue(), ev.currentTarget);
      });

      bind(`[data-action="hint"][data-quest="${q.id}"]`, () => {
        const idx = hintStep[q.id] || 0;
        const hintEl = document.getElementById(`hint-${q.id}`);
        if (hintEl) {
          if (idx < q.hints.length) {
            hintEl.innerHTML = `<strong>💡 Hint ${idx + 1}/${q.hints.length}:</strong> ${q.hints[idx]}`;
            hintStep[q.id] = idx + 1;
          } else {
            hintEl.innerHTML = `<strong>💡 Solution loaded?</strong> Click <b>Load Solution</b> if you'd like to inspect a working answer, then tweak it yourself!`;
          }
          hintEl.classList.add("show");
        }
      });

      bind(`[data-action="solution"][data-quest="${q.id}"]`, () => {
        editors[q.id].setValue(q.solution);
        runNow();
      });

      bind(`[data-action="reset"][data-quest="${q.id}"]`, () => {
        editors[q.id].setValue(q.starter);
        hintStep[q.id] = 0;
        const hintEl = document.getElementById(`hint-${q.id}`);
        if (hintEl) hintEl.classList.remove("show");
        const vEl = document.getElementById(`verdict-${q.id}`);
        if (vEl) vEl.classList.remove("show");
        runNow();
      });

      // Run initial starter silently so learners see live output right away
      runNow();
    });

    // Wire Quest 8: Bug-Hunter Arcade (5 interactive bug puzzles)
    const bugTa = document.getElementById("ed-step8");
    if (bugTa) {
      const loadBug = (idx) => {
        activeBugIdx = idx;
        const p = BUG_PUZZLES[idx];
        document.querySelectorAll("[data-bug-tab]").forEach(btn => {
          btn.classList.toggle("active", Number(btn.dataset.bugTab) === idx);
        });
        const briefEl = document.getElementById("bugBrief");
        if (briefEl) briefEl.innerHTML = `<strong>${p.title}:</strong> ${p.brief}`;
        const fnameEl = document.getElementById("bugFilename");
        if (fnameEl) fnameEl.textContent = `${p.id}.hphp`;
        const vEl = document.getElementById("verdict-step8");
        if (vEl) vEl.classList.remove("show");
        bugEditor.setValue(p.broken);
        const res = runSandbox(p.broken);
        renderRunResult("step8", res, "instant");
      };

      const checkActiveBug = () => {
        const p = BUG_PUZZLES[activeBugIdx];
        const code = bugEditor.getValue();
        const res = runSandbox(code);
        renderRunResult("step8", res, "instant");
        const ok = p.check(res);
        const vEl = document.getElementById("verdict-step8");
        if (vEl) {
          vEl.className = "mission-verdict show " + (ok ? "pass" : "fail");
          vEl.innerHTML = ok
            ? `<strong>🐛 Bug Squashed!</strong> <code>${p.title}</code> is fixed! ${activeBugIdx < BUG_PUZZLES.length - 1 ? "Click the next Bug tab above to keep hunting!" : "You've reached the last bug!"}`
            : `<strong>Still buggy!</strong> Read the Beginner Error Doctor note above, fix the bug, and click <b>Check Fix</b> again.`;
        }
        if (ok && !progress.bugs.includes(p.id)) {
          progress.bugs.push(p.id);
          progress.xp += 40;
          saveProgress(progress);
          updateHUD();
          showToast(`Bug Squashed! +40 XP`, `${p.title} fixed (${progress.bugs.length}/5 bugs squashed)`);
          if (progress.bugs.length >= 3) {
            awardQuest("step8", 120, "Bug-Hunter Lab");
          }
        }
      };

      bugEditor = createCM(bugTa, checkActiveBug);
      document.querySelectorAll("[data-bug-tab]").forEach(btn => {
        btn.addEventListener("click", () => loadBug(Number(btn.dataset.bugTab)));
      });
      const bind8 = (act, fn) => {
        const el = document.querySelector(`[data-action="${act}"][data-quest="step8"]`);
        if (el) el.addEventListener("click", fn);
      };
      bind8("run", () => {
        const res = runSandbox(bugEditor.getValue());
        renderRunResult("step8", res, "instant");
      });
      bind8("check", checkActiveBug);
      bind8("real", (ev) => {
        const p = BUG_PUZZLES[activeBugIdx];
        runOnRealCompiler("step8", `${p.id}.hphp`, bugEditor.getValue(), ev.currentTarget);
      });
      bind8("solution", () => {
        bugEditor.setValue(BUG_PUZZLES[activeBugIdx].solution);
        checkActiveBug();
      });
      bind8("reset", () => loadBug(activeBugIdx));
      loadBug(0);
    }

    // Wire "Predict the Output" Quick Quizzes
    document.querySelectorAll(".quiz-box").forEach(box => {
      const qid = box.dataset.quizId;
      const correct = box.dataset.correct;
      const explain = box.dataset.explain || "";
      const fb = box.querySelector(".quiz-feedback");
      box.querySelectorAll(".quiz-opt").forEach(btn => {
        btn.addEventListener("click", () => {
          const val = btn.dataset.val;
          const isRight = val === correct;
          box.querySelectorAll(".quiz-opt").forEach(b => b.classList.remove("is-wrong"));
          if (isRight) {
            btn.classList.add("is-correct");
            if (fb) {
              fb.className = "quiz-feedback show ok";
              fb.innerHTML = `<strong>✅ Spot on!</strong> ${explain}`;
            }
            if (qid && !progress.quizzes.includes(qid)) {
              progress.quizzes.push(qid);
              progress.xp += 25;
              saveProgress(progress);
              updateHUD();
              showToast("Quick Quiz Correct! +25 XP", "Sharp eye — keep going!");
            }
          } else {
            btn.classList.add("is-wrong");
            if (fb) {
              fb.className = "quiz-feedback show bad";
              fb.innerHTML = `<strong>Not quite!</strong> Think carefully and try another answer (or test it in the editor below).`;
            }
          }
        });
      });
    });

    // Reset progress button
    const resetBtn = document.getElementById("hudResetBtn");
    if (resetBtn) {
      resetBtn.addEventListener("click", () => {
        progress = { quests: [], bugs: [], quizzes: [], xp: 0, streak: 0 };
        saveProgress(progress);
        updateHUD();
        showToast("Progress Reset", "Fresh adventure started — have fun!");
      });
    }

    updateHUD();
  }

  if (typeof document !== "undefined") {
    document.addEventListener("DOMContentLoaded", initTutorialUI);
  }

  // Export for Node.js verification & external inspection
  const api = { runSandbox, diagnoseError, QUESTS, BUG_PUZZLES };
  if (typeof module !== "undefined" && module.exports) module.exports = api;
  else root.HolyPhpTutorial = api;
})(typeof globalThis !== "undefined" ? globalThis : window);
