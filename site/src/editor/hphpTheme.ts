import { EditorView } from '@codemirror/view';
import { HighlightStyle, syntaxHighlighting } from '@codemirror/language';
import { tags as t } from '@lezer/highlight';

export const hphpEditorTheme = EditorView.theme({
  '&': {
    backgroundColor: 'var(--editor)',
    color: 'var(--text)',
    fontFamily: 'var(--font-code)',
  },
  '.cm-content': {
    caretColor: 'var(--accent)',
    padding: '12px 0',
  },
  '.cm-cursor, .cm-dropCursor': {
    borderLeftColor: 'var(--accent)',
    borderLeftWidth: '2px',
  },
  '&.cm-focused .cm-selectionBackground, .cm-selectionBackground, .cm-content ::selection': {
    backgroundColor: 'color-mix(in srgb, var(--accent) 22%, transparent)',
  },
  '.cm-activeLine': {
    backgroundColor: 'color-mix(in srgb, var(--raised) 55%, transparent)',
  },
  '.cm-activeLineGutter': {
    backgroundColor: 'transparent',
    color: 'var(--text)',
  },
  '.cm-gutters': {
    backgroundColor: 'var(--editor)',
    color: 'var(--muted)',
    borderRight: '1px solid var(--border)',
    paddingRight: '4px',
  },
  '.cm-lineNumbers .cm-gutterElement': {
    padding: '0 10px 0 12px',
    minWidth: '34px',
  },
  '.cm-matchingBracket': {
    backgroundColor: 'var(--accent-soft)',
    color: 'var(--accent)',
    outline: '1px solid color-mix(in srgb, var(--accent) 45%, transparent)',
  },
  '.cm-lintRange-error': {
    textDecoration: 'underline wavy var(--error)',
    textUnderlineOffset: '2px',
  },
  '.cm-lintRange-warning': {
    textDecoration: 'underline wavy var(--warning)',
    textUnderlineOffset: '2px',
  },
});

export const hphpHighlightStyle = syntaxHighlighting(
  HighlightStyle.define([
    { tag: [t.keyword, t.controlKeyword, t.operatorKeyword], color: 'var(--syntax-keyword)', fontWeight: '500' },
    { tag: [t.typeName, t.className], color: 'var(--syntax-type)' },
    { tag: [t.function(t.variableName), t.standard(t.variableName)], color: 'var(--syntax-function)' },
    { tag: [t.string, t.special(t.string)], color: 'var(--syntax-string)' },
    { tag: [t.number, t.bool, t.null], color: 'var(--syntax-number)' },
    { tag: [t.lineComment, t.blockComment], color: 'var(--syntax-comment)', fontStyle: 'italic' },
    { tag: [t.variableName], color: 'var(--syntax-var)' },
    { tag: [t.operator], color: 'var(--cyan)' },
  ])
);
