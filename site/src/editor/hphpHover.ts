import { hoverTooltip, type EditorView, type Tooltip } from '@codemirror/view';
import { BUILTIN_MAP, extractProjectSymbols } from './hphpCompletion';

export type HoverKind = 'builtin' | 'function' | 'variable' | 'class' | 'method' | 'keyword' | 'type';

export interface HoverInfo {
  kind: HoverKind;
  title: string;
  signature: string;
  description: string;
  detail?: string;
  docHref?: string;
}

const KEYWORD_DOCS: Record<string, { sig: string; desc: string }> = {
  echo:      { sig: 'echo $value;', desc: 'Prints text or a value to the screen and automatically starts a new line.' },
  print:     { sig: 'print($value);', desc: 'Prints text or a value without adding a trailing newline.' },
  if:        { sig: 'if ($condition) { ... }', desc: 'Runs the block inside curly braces only when the condition is true.' },
  elseif:    { sig: 'elseif ($condition) { ... }', desc: 'Checks another condition when the previous if/elseif was false.' },
  else:      { sig: 'else { ... }', desc: 'Runs when none of the earlier if/elseif conditions matched.' },
  match:     { sig: 'match ($value) { ... }', desc: 'Picks a result cleanly by matching a value against several cases.' },
  for:       { sig: 'for ($i = 0; $i < $n; $i++) { ... }', desc: 'Repeats a block a counted number of times.' },
  foreach:   { sig: 'foreach ($list as $item) { ... }', desc: 'Visits every item inside a list or map one by one.' },
  while:     { sig: 'while ($condition) { ... }', desc: 'Keeps repeating a block as long as the condition stays true.' },
  break:     { sig: 'break;', desc: 'Stops the current loop immediately and continues after it.' },
  continue:  { sig: 'continue;', desc: 'Skips the rest of this loop turn and jumps to the next turn.' },
  function:  { sig: 'function name(params): ReturnType { ... }', desc: 'Defines a reusable tool (function) that takes inputs and can return a result.' },
  return:    { sig: 'return $value;', desc: 'Stops the current function and hands the value back to the caller.' },
  use:       { sig: 'function ($x) use ($outer) { ... }', desc: 'Explicitly brings an outside variable into an inline function (closure).' },
  class:     { sig: 'class Name { ... }', desc: 'Defines a custom blueprint bundling data (properties) and actions (methods).' },
  interface: { sig: 'interface Name { ... }', desc: 'Declares a contract of methods that implementing classes must provide.' },
  enum:      { sig: 'enum Name { CaseA; CaseB; }', desc: 'Defines a type with a fixed set of allowed named values.' },
  new:       { sig: 'new ClassName(...)', desc: 'Creates a real object instance from a class blueprint.' },
  extends:   { sig: 'class Child extends Parent', desc: 'Reuses and extends the fields and methods of another class.' },
  implements:{ sig: 'class Name implements Contract', desc: 'Promises that this class provides every method in the interface.' },
  public:    { sig: 'public Type $prop / function', desc: 'Accessible from anywhere, inside or outside the class.' },
  pub:       { sig: 'pub Type $prop / function', desc: 'Short alias for public — accessible from anywhere.' },
  private:   { sig: 'private Type $prop / function', desc: 'Accessible only from inside the same class.' },
  protected: { sig: 'protected Type $prop / function', desc: 'Accessible inside the class and classes that extend it.' },
  try:       { sig: 'try { ... } catch (mixed $e) { ... }', desc: 'Runs code that might fail so a catch block can handle the error cleanly.' },
  catch:     { sig: 'catch (mixed $error) { ... }', desc: 'Handles an error thrown inside the matching try block.' },
  throw:     { sig: 'throw "message";', desc: 'Signals an error and jumps to the nearest enclosing catch block.' },
  let:       { sig: 'let $name: Type = value;', desc: 'Declares a typed binding (immutable by default unless marked mut).' },
  mut:       { sig: 'let mut $name: Type = value;', desc: 'Allows updating a let binding or taking a mutable borrow (&mut).' },
  own:       { sig: 'own ClassName', desc: 'Marks a value as having exactly one owner at a time (moves on assignment).' },
  import:    { sig: 'import "./file.hphp";', desc: 'Loads functions and classes from another file or package.' },
  unsafe:    { sig: 'unsafe { ... }', desc: 'Opt-in block for low-level operations like raw pointers or SQLite handles.' },
  static:    { sig: 'static function / $prop', desc: 'Belongs to the class itself rather than an individual object copy.' },
  const:     { sig: 'const NAME = value;', desc: 'Defines a fixed value that never changes.' },
  true:      { sig: 'true (bool)', desc: 'Boolean "yes" value.' },
  false:     { sig: 'false (bool)', desc: 'Boolean "no" value.' },
  null:      { sig: 'null', desc: 'Represents an intentionally empty / missing value.' },
};

const TYPE_DOCS: Record<string, { sig: string; desc: string }> = {
  int:       { sig: 'int', desc: 'Whole number with no decimal point (e.g. 0, 42, -7).' },
  float:     { sig: 'float', desc: 'Number with a decimal point (e.g. 3.14, 19.99).' },
  string:    { sig: 'string', desc: 'Sequence of text characters inside quotes.' },
  bool:      { sig: 'bool', desc: 'Yes/no value: only true or false.' },
  array:     { sig: 'array / [Type]', desc: 'Ordered list or key-value map holding multiple values.' },
  void:      { sig: 'void', desc: 'Used on functions that perform an action and return nothing.' },
  mixed:     { sig: 'mixed', desc: 'Can hold a value of any type.' },
  own:       { sig: 'own ClassName', desc: 'Single-owner handle; assigning moves ownership instead of copying.' },
  Exception: { sig: 'Exception', desc: 'Built-in error object with a message describing what went wrong.' },
  callable:  { sig: 'callable', desc: 'A function or inline closure value that can be called.' },
};

function getLineNumber(src: string, index: number): number {
  let line = 1;
  for (let i = 0; i < index && i < src.length; i++) {
    if (src.charCodeAt(i) === 10) line++;
  }
  return line;
}

function getPrecedingComment(lines: string[], zeroBasedLine: number): string {
  const comments: string[] = [];
  for (let i = zeroBasedLine - 1; i >= 0 && comments.length < 2; i--) {
    const t = lines[i].trim();
    if (t.startsWith('//')) {
      comments.unshift(t.replace(/^\/\/\s?/, ''));
    } else if (t === '') {
      break;
    } else {
      break;
    }
  }
  return comments.join(' ');
}

/** Determine whether `pos` sits inside a comment or string literal (returns 'double' for double-quoted string). */
function scanContextAt(source: string, pos: number): 'code' | 'comment' | 'single' | 'double' {
  let i = 0;
  let state: 'code' | 'lineComment' | 'blockComment' | 'single' | 'double' = 'code';
  while (i < pos && i < source.length) {
    const ch = source[i];
    const next = source[i + 1];
    if (state === 'code') {
      if (ch === '/' && next === '/') { state = 'lineComment'; i += 2; continue; }
      if (ch === '#') { state = 'lineComment'; i++; continue; }
      if (ch === '/' && next === '*') { state = 'blockComment'; i += 2; continue; }
      if (ch === '"') { state = 'double'; i++; continue; }
      if (ch === "'") { state = 'single'; i++; continue; }
    } else if (state === 'lineComment') {
      if (ch === '\n') state = 'code';
    } else if (state === 'blockComment') {
      if (ch === '*' && next === '/') { state = 'code'; i += 2; continue; }
    } else if (state === 'single') {
      if (ch === '\\') { i += 2; continue; }
      if (ch === "'") state = 'code';
    } else if (state === 'double') {
      if (ch === '\\') { i += 2; continue; }
      if (ch === '"') state = 'code';
    }
    i++;
  }
  if (state === 'lineComment' || state === 'blockComment') return 'comment';
  return state;
}

function escapeRegExp(s: string): string {
  return s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
}

function inferExprType(expr: string, allSources: string[]): string {
  const e = expr.trim().replace(/;$/, '').trim();
  if (!e) return 'unknown';
  if (/^["']/.test(e)) return 'string';
  if (/^(true|false)\b/.test(e)) return 'bool';
  if (/^null\b/.test(e)) return 'null';
  if (/^\[/.test(e)) return 'array';
  if (/^-?[0-9][0-9_]*\.[0-9_]+$/.test(e)) return 'float';
  if (/^-?[0-9][0-9_]*$/.test(e)) return 'int';
  const newM = e.match(/^new\s+([A-Za-z_][A-Za-z0-9_]*)/);
  if (newM) return newM[1];
  const castM = e.match(/^\(\s*(int|float|string|bool|array)\s*\)/);
  if (castM) return castM[1];
  const fnM = e.match(/^([A-Za-z_][A-Za-z0-9_]*)\s*\(/);
  if (fnM) {
    const b = BUILTIN_MAP.get(fnM[1]);
    if (b) {
      const rm = b.sig.match(/:\s*([A-Za-z0-9_|?<>[\]]+)$/);
      if (rm) return rm[1];
    }
    for (const src of allSources) {
      const fm = src.match(new RegExp(`\\bfunction\\s+${escapeRegExp(fnM[1])}\\s*\\([^)]*\\)\\s*:\\s*([A-Za-z0-9_|?<>\\[\\]]+)`));
      if (fm) return fm[1];
    }
  }
  if (/^function\s*\(/.test(e)) return 'callable';
  if (/^match\s*\(/.test(e)) return 'inferred';
  if (/\s\.\s|\."\s*|"\s*\./.test(e)) return 'string';
  if (/^[0-9\s+\-*/().]+$/.test(e)) return e.includes('.') ? 'float' : 'int';
  return 'inferred';
}

function resolveVariableHover(varName: string, sources: string[]): HoverInfo {
  const esc = escapeRegExp(varName);
  const src = sources[0] || '';
  const lines = src.split('\n');

  if (varName === '$this') {
    return {
      kind: 'variable',
      title: '$this',
      signature: '$this: current object instance',
      description: 'Refers to the specific object whose method is currently running.',
    };
  }

  let inferredType = '';
  let role = '';
  const assignLines: number[] = [];

  for (let idx = 0; idx < lines.length; idx++) {
    const line = lines[idx];
    const trimmed = line.trim();
    if (trimmed.startsWith('//') || trimmed.startsWith('#')) continue;

    // let (mut )?$var: Type = expr
    const letRe = new RegExp(`\\blet\\s+(mut\\s+)?${esc}\\s*:\\s*([^=;]+?)(?:\\s*=\\s*(.+?))?;`);
    const lm = line.match(letRe);
    if (lm) {
      inferredType = lm[2].trim();
      role = lm[1] ? 'Mutable binding' : 'Immutable binding';
      assignLines.push(idx + 1);
      continue;
    }

    // class property: public/private/protected Type $var
    const propRe = new RegExp(`\\b(?:pub|public|private|protected)\\s+(?:static\\s+)?([A-Za-z0-9_|?<>\\[\\]]+)\\s+${esc}\\b`);
    const pm = line.match(propRe);
    if (pm) {
      inferredType = pm[1].trim();
      role = 'Class property';
      assignLines.push(idx + 1);
      continue;
    }

    // function parameter: Type (&)?$var
    const paramRe = new RegExp(`\\bfunction\\s+([A-Za-z_][A-Za-z0-9_]*)?\\s*\\([^)]*?([A-Za-z0-9_|?<>\\[\\]]+)\\s+(&)?${esc}\\b`);
    const fm = line.match(paramRe);
    if (fm) {
      inferredType = fm[2].trim() + (fm[3] ? ' (reference)' : '');
      role = fm[1] ? `Parameter of ${fm[1]}()` : 'Function parameter';
      assignLines.push(idx + 1);
      continue;
    }

    // plain assignment: $var = expr;
    const assignRe = new RegExp(`(^|[^A-Za-z0-9_>])${esc}\\s*=\\s*([^=].*)$`);
    const am = line.match(assignRe);
    if (am) {
      const exprType = inferExprType(am[2], sources);
      if (!inferredType && exprType !== 'unknown') inferredType = exprType;
      if (!role) role = 'Variable';
      assignLines.push(idx + 1);
    }

    // foreach ($list as $var)
    const feRe = new RegExp(`\\bforeach\\s*\\([^)]*\\bas\\s+(?:\\$[A-Za-z0-9_]+\\s*=>\\s*)?${esc}\\b`);
    if (feRe.test(line)) {
      if (!role) role = 'Loop item variable';
      if (!inferredType) inferredType = 'element';
      assignLines.push(idx + 1);
    }
  }

  const displayType = inferredType || 'mixed';
  const detail =
    assignLines.length === 0
      ? 'Declared in scope'
      : assignLines.length === 1
      ? `Line ${assignLines[0]}`
      : `Assigned on lines ${assignLines.slice(0, 4).join(', ')}${assignLines.length > 4 ? '…' : ''}`;

  return {
    kind: 'variable',
    title: varName,
    signature: `${varName}: ${displayType}`,
    description: role || 'Local variable storing a value in memory.',
    detail,
  };
}

export function resolveHoverAt(
  source: string,
  pos: number,
  extraSources: string[] = []
): { from: number; to: number; info: HoverInfo } | null {
  if (pos < 0 || pos >= source.length) return null;

  const ctx = scanContextAt(source, pos);
  if (ctx === 'comment' || ctx === 'single') return null;

  const isIdent = (ch: string) => /[A-Za-z0-9_]/.test(ch);

  // Expand to full token around cursor (including leading '$')
  let from = pos;
  let to = pos;
  if (isIdent(source[pos]) || source[pos] === '$') {
    while (from > 0 && isIdent(source[from - 1])) from--;
    if (from > 0 && source[from - 1] === '$') from--;
    while (to < source.length && isIdent(source[to])) to++;
  } else if (pos > 0 && isIdent(source[pos - 1])) {
    from = pos - 1;
    while (from > 0 && isIdent(source[from - 1])) from--;
    if (from > 0 && source[from - 1] === '$') from--;
    to = pos;
  } else {
    return null;
  }

  const word = source.slice(from, to);
  if (!word) return null;

  const allSources = [source, ...extraSources];

  // Inside double-quoted strings, only show tooltips for interpolated $variables
  if (ctx === 'double') {
    if (word.startsWith('$') && word.length > 1) {
      return { from, to, info: resolveVariableHover(word, allSources) };
    }
    return null;
  }

  // 1. Variable ($name)
  if (word.startsWith('$') && word.length > 1) {
    return { from, to, info: resolveVariableHover(word, allSources) };
  }

  // Check preceding operator (-> or ::)
  const before = source.slice(Math.max(0, from - 40), from).trimEnd();
  const syms = extractProjectSymbols(allSources);

  // 2. Method / property after ->
  if (before.endsWith('->')) {
    const recvM = before.match(/(\$[A-Za-z_][A-Za-z0-9_]*)\s*->$/);
    const recvType = recvM ? syms.varTypes.get(recvM[1]) : undefined;
    if (recvType) {
      const cls = syms.classes.get(recvType);
      const mem = cls?.members.find((m) => m.label === word);
      if (mem) {
        return {
          from,
          to,
          info: {
            kind: 'method',
            title: `${recvType}->${word}`,
            signature: `${recvType}->${word}${mem.detail || ''}`,
            description: mem.type === 'method' ? `Method defined on class ${recvType}.` : `Property on class ${recvType}.`,
          },
        };
      }
    }
    // Search all classes if receiver is $this or untyped
    for (const [cname, cls] of syms.classes) {
      const mem = cls.members.find((m) => m.label === word);
      if (mem) {
        return {
          from,
          to,
          info: {
            kind: 'method',
            title: `${cname}->${word}`,
            signature: `${cname}->${word}${mem.detail || ''}`,
            description: mem.type === 'method' ? `Method defined on class ${cname}.` : `Property on class ${cname}.`,
          },
        };
      }
    }
  }

  // 3. Enum case / static member after ::
  if (before.endsWith('::')) {
    const clsM = before.match(/([A-Za-z_][A-Za-z0-9_]*)\s*::$/);
    if (clsM) {
      const cname = clsM[1];
      return {
        from,
        to,
        info: {
          kind: 'class',
          title: `${cname}::${word}`,
          signature: `${cname}::${word}`,
          description: `Case or static member of ${cname}.`,
        },
      };
    }
  }

  // 4. Builtin function or constant
  const builtin = BUILTIN_MAP.get(word);
  if (builtin) {
    const retText = builtin.returns ? builtin.returns.slice(0, 140) + (builtin.returns.length > 140 ? '…' : '') : '';
    const detail = retText
      ? `Returns${builtin.returnType ? ` (${builtin.returnType})` : ''}: ${retText}`
      : builtin.returnType
      ? `Returns: ${builtin.returnType}`
      : undefined;
    return {
      from,
      to,
      info: {
        kind: 'builtin',
        title: builtin.name,
        signature: builtin.sig,
        description: builtin.desc || 'Built-in HolyPHP function.',
        detail,
        docHref: `/reference/builtins/${builtin.name}/`,
      },
    };
  }

  // 5. User-defined function
  const fn = syms.funcs.get(word);
  if (fn) {
    const fnRe = new RegExp(`\\bfunction\\s+${escapeRegExp(word)}\\s*\\(`);
    const fm = source.match(fnRe);
    const lineNum = fm && fm.index !== undefined ? getLineNumber(source, fm.index) : null;
    const comment = lineNum ? getPrecedingComment(source.split('\n'), lineNum - 1) : '';
    return {
      from,
      to,
      info: {
        kind: 'function',
        title: fn.name,
        signature: `function ${fn.sig}`,
        description: comment || 'Function defined in this program.',
        detail: lineNum ? `Defined on line ${lineNum}` : undefined,
      },
    };
  }

  // 6. Class / interface / enum
  const clsMatch = source.match(new RegExp(`\\b(class|interface|enum)\\s+${escapeRegExp(word)}\\b`));
  if (clsMatch && clsMatch.index !== undefined) {
    const lineNum = getLineNumber(source, clsMatch.index);
    const kindWord = clsMatch[1];
    return {
      from,
      to,
      info: {
        kind: 'class',
        title: word,
        signature: `${kindWord} ${word}`,
        description:
          kindWord === 'enum'
            ? 'Enum type representing a fixed set of named choices.'
            : kindWord === 'interface'
            ? 'Interface contract listing required methods.'
            : 'Custom class blueprint bundling data and methods.',
        detail: `Defined on line ${lineNum}`,
      },
    };
  }

  // 7. Keyword docs (prefer keyword when followed by '(' only for echo/print/if/etc.)
  const kw = KEYWORD_DOCS[word];
  if (kw) {
    return {
      from,
      to,
      info: {
        kind: 'keyword',
        title: word,
        signature: kw.sig,
        description: kw.desc,
      },
    };
  }

  // 8. Built-in type docs
  const ty = TYPE_DOCS[word];
  if (ty) {
    return {
      from,
      to,
      info: {
        kind: 'type',
        title: word,
        signature: ty.sig,
        description: ty.desc,
      },
    };
  }

  return null;
}

export function buildHoverCardDom(info: HoverInfo): HTMLElement {
  const card = document.createElement('div');
  card.className = 'hphp-hover-card';

  const head = document.createElement('div');
  head.className = 'hphp-hover-head';

  const badge = document.createElement('span');
  badge.className = 'hphp-hover-badge';
  badge.dataset.kind = info.kind;
  badge.textContent = info.kind;
  head.appendChild(badge);

  const title = document.createElement('span');
  title.style.fontFamily = 'var(--font-code)';
  title.style.fontSize = '11px';
  title.style.color = 'var(--muted)';
  title.textContent = info.title;
  head.appendChild(title);
  card.appendChild(head);

  const sig = document.createElement('div');
  sig.className = 'hphp-hover-sig';
  sig.textContent = info.signature;
  card.appendChild(sig);

  const desc = document.createElement('div');
  desc.className = 'hphp-hover-desc';
  desc.textContent = info.description;
  card.appendChild(desc);

  if (info.detail) {
    const det = document.createElement('div');
    det.className = 'hphp-hover-detail';
    det.textContent = info.detail;
    card.appendChild(det);
  }

  if (info.docHref) {
    const link = document.createElement('a');
    link.className = 'hphp-hover-link';
    link.href = info.docHref;
    link.textContent = 'Open reference docs →';
    card.appendChild(link);
  }

  return card;
}

export function createHphpHoverExtension(getExtraSources: () => string[]) {
  return hoverTooltip(
    (view: EditorView, pos: number): Tooltip | null => {
      const source = view.state.doc.toString();
      const found = resolveHoverAt(source, pos, getExtraSources());
      if (!found) return null;
      return {
        pos: found.from,
        end: found.to,
        above: true,
        create: () => ({ dom: buildHoverCardDom(found.info) }),
      };
    },
    { hoverTime: 220 }
  );
}
