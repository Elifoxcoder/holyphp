import { BUILTIN_MAP, type ProjectSymbols } from './hphpCompletion';

export interface SignatureHelpInfo {
  name: string;
  params: string[];
  activeParam: number;
  returnType: string;
  description: string;
}

export function getSignatureHelpAt(
  source: string,
  cursorPos: number,
  symbols?: ProjectSymbols
): SignatureHelpInfo | null {
  const start = Math.max(0, cursorPos - 300);
  const slice = source.slice(start, cursorPos);

  let depth = 0;
  let commas = 0;
  let openIdx = -1;
  for (let i = slice.length - 1; i >= 0; i--) {
    const ch = slice[i];
    if (ch === ')') depth++;
    else if (ch === '(') {
      if (depth === 0) { openIdx = i; break; }
      depth--;
    } else if (ch === ',' && depth === 0) {
      commas++;
    }
  }
  if (openIdx < 0) return null;

  const before = slice.slice(0, openIdx);
  const match = before.match(/([A-Za-z_][A-Za-z0-9_]*)\s*$/);
  if (!match) return null;
  const fnName = match[1];

  const b = BUILTIN_MAP.get(fnName);
  if (b) {
    const retMatch = b.sig.match(/:\s*([A-Za-z0-9_|?<>]+)$/);
    const active = b.params[commas];
    return {
      name: b.name,
      params: b.params.map((p) => `${p.type} ${p.name}${p.optional ? '?' : ''}`),
      activeParam: commas,
      returnType: retMatch ? retMatch[1] : '',
      description: active?.description || b.desc,
    };
  }

  const local = symbols?.funcs.get(fnName);
  if (local) {
    const retMatch = local.sig.match(/:\s*([A-Za-z0-9_|?<>]+)$/);
    return {
      name: local.name,
      params: local.params,
      activeParam: commas,
      returnType: retMatch ? retMatch[1] : '',
      description: 'Local function',
    };
  }

  return null;
}
