import type { Completion, CompletionContext, CompletionResult } from '@codemirror/autocomplete';
import { snippetCompletion } from '@codemirror/autocomplete';
import builtinsRaw from '@/generated/builtins.json';
import packagesRaw from '@/generated/packages-summary.json';
import { HPHP_KEYWORDS, HPHP_TYPES } from './hphpLanguage';

export interface BuiltinMeta {
  name: string;
  sig: string;
  desc: string;
  params: Array<{ name: string; type: string; description: string; optional: boolean }>;
  returns: string;
  returnType?: string;
  isConstant?: boolean;
  unsafe: boolean;
  category: string;
}

export const BUILTINS = builtinsRaw as BuiltinMeta[];
export const BUILTIN_MAP = new Map<string, BuiltinMeta>(BUILTINS.map((b) => [b.name, b]));

export const PACKAGES = (packagesRaw as Array<{ name: string; source: string; description: string; symbolCount: number }>);

const SNIPPETS: Completion[] = [
  snippetCompletion('for ($${i} = 0; $${i} < $${n}; $${i}++) {\n    ${}\n}', { label: 'fori', detail: 'for loop', type: 'snippet', boost: 20 }),
  snippetCompletion('foreach ($${items} as $${item}) {\n    ${}\n}', { label: 'foreach', detail: 'foreach list', type: 'snippet', boost: 18 }),
  snippetCompletion('foreach ($${map} as $${key} => $${val}) {\n    ${}\n}', { label: 'forek', detail: 'foreach map', type: 'snippet', boost: 17 }),
  snippetCompletion('function ${name}(${int $x}): ${int} {\n    return ${$x};\n}', { label: 'func', detail: 'typed function', type: 'snippet', boost: 16 }),
  snippetCompletion('fn(${int $x}) => ${$x}', { label: 'fn', detail: 'arrow closure', type: 'snippet', boost: 15 }),
  snippetCompletion('class ${Name} {\n    pub ${string} $${field};\n\n    pub function __construct(${string} $${field}) {\n        $this->${field} = $${field};\n    }\n}', { label: 'class', detail: 'class + constructor', type: 'snippet', boost: 15 }),
  snippetCompletion('enum ${Status} {\n    case ${Pending};\n    case ${Done};\n}', { label: 'enum', detail: 'enum declaration', type: 'snippet', boost: 14 }),
  snippetCompletion('interface ${Name} {\n    pub function ${method}(): ${void};\n}', { label: 'iface', detail: 'interface', type: 'snippet', boost: 12 }),
  snippetCompletion('match ($${value}) {\n    ${1} => "${one}",\n    _ => "${other}"\n};', { label: 'match', detail: 'match expression', type: 'snippet', boost: 16 }),
  snippetCompletion('try {\n    ${}\n} catch (Exception $e) {\n    echo $e->getMessage();\n}', { label: 'try', detail: 'try / catch', type: 'snippet', boost: 14 }),
  snippetCompletion('function ${update}(int &$${x}): void {\n    $${x} += 1;\n}', { label: 'borrow', detail: 'mutable borrow fn', type: 'snippet', boost: 13 }),
  snippetCompletion('println("${msg}", GREEN);', { label: 'println', detail: 'colored output', type: 'snippet', boost: 13 }),
  snippetCompletion('$${val} = input("> ");', { label: 'input', detail: 'read stdin', type: 'snippet', boost: 12 }),
  snippetCompletion('import "${testing}";\n\nassert_eq(${1 + 1}, ${2});\necho "OK\\n";', { label: 'test', detail: 'testing assertion', type: 'snippet', boost: 11 }),
  snippetCompletion('import "${http}";', { label: 'import', detail: 'import package', type: 'snippet', boost: 12 }),
];

export interface ProjectSymbols {
  vars: Set<string>;
  funcs: Map<string, { name: string; sig: string; params: string[] }>;
  classes: Map<string, { members: Completion[]; statics: Completion[] }>;
  varTypes: Map<string, string>;
}

export function extractProjectSymbols(sources: string[]): ProjectSymbols {
  const vars = new Set<string>();
  const funcs = new Map<string, { name: string; sig: string; params: string[] }>();
  const classes = new Map<string, { members: Completion[]; statics: Completion[] }>();
  const varTypes = new Map<string, string>();

  for (const src of sources) {
    for (const m of src.matchAll(/\$[A-Za-z_][A-Za-z0-9_]*/g)) vars.add(m[0]);
    for (const m of src.matchAll(/\bfunction\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)(?:\s*:\s*([A-Za-z0-9_|?<>]+))?/g)) {
      const ret = m[3] ? `: ${m[3]}` : '';
      funcs.set(m[1], {
        name: m[1],
        sig: `${m[1]}(${m[2].trim()})${ret}`,
        params: m[2].trim() ? m[2].split(',').map((s) => s.trim()) : [],
      });
    }
    for (const m of src.matchAll(/\$([A-Za-z_][A-Za-z0-9_]*)\s*=\s*new\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(/g)) {
      varTypes.set('$' + m[1], m[2]);
    }
    for (const m of src.matchAll(/\b([A-Za-z_][A-Za-z0-9_]*)\s+\$([A-Za-z_][A-Za-z0-9_]*)/g)) {
      if (/^[A-Z]/.test(m[1])) varTypes.set('$' + m[2], m[1]);
    }

    const clsRe = /\b(class|interface|enum)\s+([A-Za-z_][A-Za-z0-9_]*)[^{]*\{/g;
    let cm: RegExpExecArray | null;
    while ((cm = clsRe.exec(src)) !== null) {
      const kind = cm[1];
      const cname = cm[2];
      let d = 1;
      let i = cm.index + cm[0].length;
      while (i < src.length && d > 0) {
        if (src[i] === '{') d++;
        else if (src[i] === '}') d--;
        i++;
      }
      const body = src.slice(cm.index + cm[0].length, i - 1);
      const members: Completion[] = [];
      const statics: Completion[] = [];
      if (kind === 'enum') {
        for (const ec of body.matchAll(/\bcase\s+([A-Za-z_][A-Za-z0-9_]*)/g)) {
          statics.push({ label: ec[1], type: 'enum', detail: `${cname} case` });
        }
      }
      for (const mm of body.matchAll(/\b(static\s+)?function\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)(?:\s*:\s*([A-Za-z0-9_|?<>]+))?/g)) {
        const item: Completion = {
          label: mm[2],
          type: 'method',
          detail: `(${mm[3].trim()})${mm[4] ? ': ' + mm[4] : ''}`,
        };
        if (mm[1]) statics.push(item);
        else if (mm[2] !== '__construct') members.push(item);
      }
      for (const pm of body.matchAll(/\b(?:pub|public|private|protected)\s+(static\s+)?(?:[A-Za-z0-9_|?<>]+\s+)?\$([A-Za-z_][A-Za-z0-9_]*)/g)) {
        const item: Completion = { label: pm[2], type: 'property', detail: 'property' };
        if (pm[1]) statics.push(item);
        else members.push(item);
      }
      classes.set(cname, { members, statics });
    }
  }
  return { vars, funcs, classes, varTypes };
}

export function createHphpCompletionSource(getProjectSources: () => string[]) {
  return (context: CompletionContext): CompletionResult | null => {
    const line = context.state.doc.lineAt(context.pos);
    const before = line.text.slice(0, context.pos - line.from);

    // 1. import "..." / use ...
    const imp = before.match(/(?:import\s+["']|use\s+)([A-Za-z0-9_]*)$/);
    if (imp) {
      return {
        from: context.pos - imp[1].length,
        options: PACKAGES.map((p) => ({
          label: p.name,
          type: 'namespace',
          detail: `${p.source} · ${p.symbolCount} symbols`,
          info: p.description,
        })),
      };
    }

    const sources = getProjectSources();
    const syms = extractProjectSymbols(sources);

    // 2. $obj->member
    const mem = before.match(/(\$[A-Za-z_][A-Za-z0-9_]*)->([A-Za-z0-9_]*)$/);
    if (mem) {
      const clsName = syms.varTypes.get(mem[1]);
      const options: Completion[] = [];
      if (clsName && syms.classes.has(clsName)) {
        options.push(...syms.classes.get(clsName)!.members);
      } else {
        for (const c of syms.classes.values()) options.push(...c.members);
      }
      return { from: context.pos - mem[2].length, options };
    }

    // 3. Class::static / Enum::case
    const stat = before.match(/\b([A-Z][A-Za-z0-9_]*)::([A-Za-z0-9_]*)$/);
    if (stat && syms.classes.has(stat[1])) {
      return {
        from: context.pos - stat[2].length,
        options: syms.classes.get(stat[1])!.statics,
      };
    }

    // 4. Variables ($foo)
    const vMatch = context.matchBefore(/\$[A-Za-z0-9_]*/);
    if (vMatch) {
      return {
        from: vMatch.from,
        options: [...syms.vars].map((v) => ({
          label: v,
          type: 'variable',
          detail: syms.varTypes.get(v) || 'local',
        })),
      };
    }

    // 5. General identifier / builtin / snippet / keyword
    const word = context.matchBefore(/[A-Za-z_][A-Za-z0-9_]*/);
    if (!word && !context.explicit) return null;
    if (word && word.from === word.to && !context.explicit) return null;

    const options: Completion[] = [...SNIPPETS];
    const seen = new Set<string>();

    for (const [fn, info] of syms.funcs) {
      seen.add(fn);
      options.push({ label: fn, type: 'function', detail: info.sig, boost: 10 });
    }
    for (const cn of syms.classes.keys()) {
      seen.add(cn);
      options.push({ label: cn, type: 'class', detail: 'type', boost: 9 });
    }
    for (const b of BUILTINS) {
      if (seen.has(b.name)) continue;
      seen.add(b.name);
      options.push({
        label: b.name,
        type: b.unsafe ? 'keyword' : 'function',
        detail: `${b.sig}${b.unsafe ? ' [unsafe]' : ''}`,
        info: b.desc,
      });
    }
    for (const kw of HPHP_KEYWORDS) {
      if (!seen.has(kw)) options.push({ label: kw, type: 'keyword' });
    }
    for (const ty of HPHP_TYPES) {
      if (!seen.has(ty)) options.push({ label: ty, type: 'type' });
    }

    return {
      from: word ? word.from : context.pos,
      options,
    };
  };
}
