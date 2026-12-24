import React, { useState } from 'react';
import { Check, Copy, Play } from 'lucide-react';
import { HPHP_KEYWORDS, HPHP_TYPES } from './hphpLanguage';

type TokenKind =
  | 'plain'
  | 'keyword'
  | 'type'
  | 'class'
  | 'function'
  | 'string'
  | 'number'
  | 'comment'
  | 'var'
  | 'operator';

interface Token {
  kind: TokenKind;
  text: string;
}

const TOKEN_STYLE: Record<TokenKind, React.CSSProperties> = {
  plain: { color: 'var(--text)' },
  keyword: { color: 'var(--syntax-keyword)', fontWeight: 500 },
  type: { color: 'var(--syntax-type)' },
  class: { color: 'var(--syntax-type)' },
  function: { color: 'var(--syntax-function)' },
  string: { color: 'var(--syntax-string)' },
  number: { color: 'var(--syntax-number)' },
  comment: { color: 'var(--syntax-comment)', fontStyle: 'italic' },
  var: { color: 'var(--syntax-var)' },
  operator: { color: 'var(--cyan)' },
};

function tokenizeLine(line: string, inBlockComment: boolean): { tokens: Token[]; inBlockComment: boolean } {
  const tokens: Token[] = [];
  let i = 0;
  let block = inBlockComment;
  const n = line.length;

  const push = (kind: TokenKind, text: string) => {
    if (!text) return;
    const prev = tokens[tokens.length - 1];
    if (prev && prev.kind === kind) {
      prev.text += text;
    } else {
      tokens.push({ kind, text });
    }
  };

  while (i < n) {
    if (block) {
      const end = line.indexOf('*/', i);
      if (end === -1) {
        push('comment', line.slice(i));
        return { tokens, inBlockComment: true };
      }
      push('comment', line.slice(i, end + 2));
      i = end + 2;
      block = false;
      continue;
    }

    const ch = line[i];

    // Whitespace
    if (ch === ' ' || ch === '\t') {
      let j = i + 1;
      while (j < n && (line[j] === ' ' || line[j] === '\t')) j++;
      push('plain', line.slice(i, j));
      i = j;
      continue;
    }

    // Line comment //
    if (ch === '/' && line[i + 1] === '/') {
      push('comment', line.slice(i));
      break;
    }

    // Block comment /* ... */
    if (ch === '/' && line[i + 1] === '*') {
      const end = line.indexOf('*/', i + 2);
      if (end === -1) {
        push('comment', line.slice(i));
        return { tokens, inBlockComment: true };
      }
      push('comment', line.slice(i, end + 2));
      i = end + 2;
      continue;
    }

    // Attribute #[...] or # line comment
    if (ch === '#') {
      if (line[i + 1] === '[') {
        const end = line.indexOf(']', i + 2);
        if (end !== -1) {
          push('keyword', line.slice(i, end + 1));
          i = end + 1;
          continue;
        }
      }
      push('comment', line.slice(i));
      break;
    }

    // PHP/HolyPHP open & close tags
    const tagMatch = line.slice(i).match(/^<\?(?:hphp|php)|\?>/);
    if (tagMatch) {
      push('keyword', tagMatch[0]);
      i += tagMatch[0].length;
      continue;
    }

    // Strings ("..." or '...')
    if (ch === '"' || ch === "'") {
      let j = i + 1;
      while (j < n) {
        const c = line[j];
        if (c === '\\') {
          j += 2;
          continue;
        }
        j++;
        if (c === ch) break;
      }
      push('string', line.slice(i, Math.min(j, n)));
      i = Math.min(j, n);
      continue;
    }

    // Variable $name
    const varMatch = line.slice(i).match(/^\$[A-Za-z_][A-Za-z0-9_]*/);
    if (varMatch) {
      push('var', varMatch[0]);
      i += varMatch[0].length;
      continue;
    }

    // Number literals
    const numMatch = line.slice(i).match(/^(?:0x[0-9a-fA-F_]+|0b[01_]+|[0-9][0-9_]*(?:\.[0-9_]+)?)/);
    if (numMatch) {
      push('number', numMatch[0]);
      i += numMatch[0].length;
      continue;
    }

    // Identifiers, keywords, types, functions, classes
    const wordMatch = line.slice(i).match(/^[A-Za-z_][A-Za-z0-9_]*/);
    if (wordMatch) {
      const word = wordMatch[0];
      const after = line.slice(i + word.length);
      if (HPHP_KEYWORDS.has(word)) {
        push('keyword', word);
      } else if (HPHP_TYPES.has(word)) {
        push('type', word);
      } else if (/^[ \t]*\(/.test(after)) {
        push('function', word);
      } else if (/^[A-Z]/.test(word)) {
        push('class', word);
      } else {
        push('plain', word);
      }
      i += word.length;
      continue;
    }

    // Operators
    const opMatch = line.slice(i).match(/^[=+\-*/%!<>?:&|^~]+/);
    if (opMatch) {
      push('operator', opMatch[0]);
      i += opMatch[0].length;
      continue;
    }

    push('plain', ch);
    i++;
  }

  return { tokens, inBlockComment: block };
}

function tokenizeHolyPhp(code: string): Token[][] {
  const lines = code.replace(/\r\n/g, '\n').split('\n');
  const out: Token[][] = [];
  let inBlock = false;
  for (const line of lines) {
    const res = tokenizeLine(line, inBlock);
    out.push(res.tokens);
    inBlock = res.inBlockComment;
  }
  return out;
}

export interface HphpCodeBlockProps {
  code: string;
  caption?: string;
  output?: string;
  onTry?: (code: string) => void;
  showCopy?: boolean;
  showLineNumbers?: boolean;
  compact?: boolean;
}

export default function HphpCodeBlock({
  code,
  caption,
  output,
  onTry,
  showCopy = true,
  showLineNumbers,
  compact = false,
}: HphpCodeBlockProps) {
  const [copied, setCopied] = useState(false);
  const trimmed = code.replace(/\n+$/, '');
  const tokenLines = tokenizeHolyPhp(trimmed);
  const lineNums = showLineNumbers ?? tokenLines.length >= 4;

  function handleCopy() {
    navigator.clipboard?.writeText(trimmed);
    setCopied(true);
    setTimeout(() => setCopied(false), 1400);
  }

  const showHeader = Boolean(caption || onTry || showCopy);

  return (
    <div
      className="rounded-[var(--radius-md)] border overflow-hidden my-3"
      style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}
    >
      {showHeader && (
        <div
          className="flex items-center justify-between gap-2 px-3 py-1.5 border-b"
          style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}
        >
          <span className="font-code text-[11px] truncate" style={{ color: 'var(--muted)' }}>
            {caption || 'HolyPHP'}
          </span>
          <div className="flex items-center gap-1.5 shrink-0">
            {showCopy && (
              <button
                type="button"
                onClick={handleCopy}
                className="inline-flex items-center gap-1 px-2 py-0.5 rounded border text-[11px] cursor-pointer transition-colors"
                style={{ borderColor: 'var(--border)', color: copied ? 'var(--accent)' : 'var(--secondary)', background: 'var(--surface)' }}
                title="Copy code"
              >
                {copied ? <Check size={11} /> : <Copy size={11} />}
                {copied ? 'Copied' : 'Copy'}
              </button>
            )}
            {onTry && (
              <button
                type="button"
                onClick={() => onTry(trimmed)}
                className="inline-flex items-center gap-1 px-2 py-0.5 rounded text-[11px] font-semibold cursor-pointer transition-colors"
                style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
                title="Load this example into the editor"
              >
                <Play size={10} /> Try in Editor
              </button>
            )}
          </div>
        </div>
      )}

      <pre
        className={`m-0 overflow-x-auto font-code leading-relaxed ${compact ? 'p-3 text-xs' : 'p-3.5 text-[12.5px]'}`}
        style={{ background: 'var(--editor)', color: 'var(--text)' }}
      >
        <code>
          {tokenLines.map((tokens, idx) => (
            <div key={idx} className="flex">
              {lineNums && (
                <span
                  aria-hidden="true"
                  className="select-none shrink-0 text-right pr-3 mr-3 border-r tabular-nums"
                  style={{
                    minWidth: '2.2rem',
                    color: 'var(--muted)',
                    borderColor: 'color-mix(in srgb, var(--border) 65%, transparent)',
                  }}
                >
                  {idx + 1}
                </span>
              )}
              <span className="whitespace-pre">
                {tokens.length === 0 ? ' ' : tokens.map((tok, ti) => (
                  <span key={ti} style={TOKEN_STYLE[tok.kind]}>
                    {tok.text}
                  </span>
                ))}
              </span>
            </div>
          ))}
        </code>
      </pre>

      {output !== undefined && output.length > 0 && (
        <div
          className="px-3.5 py-2.5 border-t"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
        >
          <div className="text-[10px] font-code uppercase tracking-wider mb-1" style={{ color: 'var(--muted)' }}>
            What appears on screen
          </div>
          <pre
            className="m-0 font-code text-xs whitespace-pre-wrap break-words"
            style={{ color: 'var(--accent)' }}
          >
            {output}
          </pre>
        </div>
      )}
    </div>
  );
}
