import { StreamLanguage } from '@codemirror/language';

export const HPHP_KEYWORDS = new Set([
  'function', 'pub', 'public', 'private', 'protected', 'return', 'if', 'else', 'elseif',
  'while', 'do', 'for', 'foreach', 'as', 'break', 'continue', 'switch', 'case', 'default',
  'match', 'enum', 'class', 'extends', 'implements', 'interface', 'trait', 'new', 'try',
  'catch', 'finally', 'throw', 'use', 'fn', 'echo', 'print', 'import', 'unsafe', 'static',
  'const', 'this', 'null', 'true', 'false', 'and', 'or', 'xor', 'let', 'mut', 'weak',
  'exit', 'die', 'global', 'include', 'require', 'declare', 'readonly', 'final', 'abstract',
  'self', 'parent',
]);

export const HPHP_TYPES = new Set([
  'int', 'float', 'bool', 'string', 'array', 'mixed', 'void', 'own', 'Rc', 'Weak',
  'Map', 'List', 'Exception', 'callable', 'object', 'never', 'iterable',
]);

export const hphpLanguage = StreamLanguage.define({
  name: 'hphp',
  token(stream) {
    if (stream.eatSpace()) return null;

    if (stream.match('//')) {
      stream.skipToEnd();
      return 'lineComment';
    }
    if (stream.peek() === '#') {
      stream.next();
      if (stream.match('[')) {
        while (!stream.eol() && stream.next() !== ']') {}
        return 'keyword';
      }
      stream.skipToEnd();
      return 'lineComment';
    }
    if (stream.match('/*')) {
      while (!stream.eol()) {
        if (stream.match('*/')) return 'blockComment';
        stream.next();
      }
      return 'blockComment';
    }
    if (stream.match(/^<\?(?:hphp|php)|\?>/)) return 'keyword';

    const ch = stream.peek();
    if (ch === '"' || ch === "'") {
      const q = stream.next();
      while (!stream.eol()) {
        const c = stream.next();
        if (c === '\\') { stream.next(); continue; }
        if (c === q) break;
      }
      return 'string';
    }

    if (stream.match(/^\$[A-Za-z_][A-Za-z0-9_]*/)) return 'variableName';
    if (stream.match(/^(?:0x[0-9a-fA-F_]+|0b[01_]+|[0-9][0-9_]*(?:\.[0-9_]+)?)/)) return 'number';

    const w = stream.match(/^[A-Za-z_][A-Za-z0-9_]*/);
    if (w) {
      const word = w[0];
      if (HPHP_KEYWORDS.has(word)) return 'keyword';
      if (HPHP_TYPES.has(word)) return 'typeName';
      if (stream.match(/^[ \t]*\(/, false)) return 'function';
      if (/^[A-Z]/.test(word)) return 'className';
      return 'name';
    }

    if (stream.match(/^[=+\-*/%!<>?:&|^~]+/)) return 'operator';
    stream.next();
    return null;
  },
  languageData: {
    commentTokens: { line: '//', block: { open: '/*', close: '*/' } },
  },
});
