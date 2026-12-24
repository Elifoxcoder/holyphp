import React, { useEffect, useRef, useState } from 'react';
import { EditorState, Compartment } from '@codemirror/state';
import { EditorView, keymap, lineNumbers, highlightActiveLine, highlightActiveLineGutter, drawSelection } from '@codemirror/view';
import { defaultKeymap, history, historyKeymap, indentWithTab } from '@codemirror/commands';
import { autocompletion, closeBrackets, closeBracketsKeymap, completionKeymap, startCompletion } from '@codemirror/autocomplete';
import { bracketMatching, indentUnit } from '@codemirror/language';
import { setDiagnostics, type Diagnostic } from '@codemirror/lint';
import { vim } from '@replit/codemirror-vim';
import { hphpLanguage } from './hphpLanguage';
import { hphpEditorTheme, hphpHighlightStyle } from './hphpTheme';
import { createHphpCompletionSource, extractProjectSymbols } from './hphpCompletion';
import { createHphpHoverExtension } from './hphpHover';
import { getSignatureHelpAt, type SignatureHelpInfo } from './signatureHelp';

export interface CodeEditorProps {
  value: string;
  onChange?: (val: string) => void;
  onRun?: () => void;
  onSave?: () => void;
  onCursor?: (line: number, col: number) => void;
  readOnly?: boolean;
  vimMode?: boolean;
  showSignatureHelp?: boolean;
  extraSources?: string[];
  diagnostics?: Diagnostic[];
  minHeight?: string;
  className?: string;
  editorRef?: React.MutableRefObject<EditorView | null>;
}

export default function CodeEditor({
  value,
  onChange,
  onRun,
  onSave,
  onCursor,
  readOnly = false,
  vimMode = false,
  showSignatureHelp = false,
  extraSources = [],
  diagnostics = [],
  minHeight = '160px',
  className = '',
  editorRef,
}: CodeEditorProps) {
  const hostRef = useRef<HTMLDivElement>(null);
  const viewRef = useRef<EditorView | null>(null);
  const vimComp = useRef(new Compartment());
  const roComp = useRef(new Compartment());
  const cbRef = useRef({ onChange, onRun, onSave, onCursor, extraSources });
  cbRef.current = { onChange, onRun, onSave, onCursor, extraSources };

  const [sigHelp, setSigHelp] = useState<SignatureHelpInfo | null>(null);

  useEffect(() => {
    if (!hostRef.current) return;

    const completionSource = createHphpCompletionSource(() => [
      viewRef.current?.state.doc.toString() || '',
      ...cbRef.current.extraSources,
    ]);

    const state = EditorState.create({
      doc: value,
      extensions: [
        vimComp.current.of(vimMode ? vim() : []),
        roComp.current.of(EditorState.readOnly.of(readOnly)),
        lineNumbers(),
        highlightActiveLine(),
        highlightActiveLineGutter(),
        drawSelection(),
        history(),
        bracketMatching(),
        closeBrackets(),
        indentUnit.of('    '),
        hphpLanguage,
        hphpEditorTheme,
        hphpHighlightStyle,
        createHphpHoverExtension(() => cbRef.current.extraSources),
        autocompletion({ override: [completionSource], activateOnTyping: true }),
        keymap.of([
          {
            key: 'Mod-Enter',
            run: () => {
              cbRef.current.onRun?.();
              return Boolean(cbRef.current.onRun);
            },
          },
          {
            key: 'Mod-s',
            run: () => {
              cbRef.current.onSave?.();
              return Boolean(cbRef.current.onSave);
            },
          },
          { key: 'Mod-Space', run: startCompletion },
          indentWithTab,
          ...closeBracketsKeymap,
          ...completionKeymap,
          ...historyKeymap,
          ...defaultKeymap,
        ]),
        EditorView.updateListener.of((update) => {
          if (update.docChanged) {
            cbRef.current.onChange?.(update.state.doc.toString());
          }
          if (update.selectionSet || update.docChanged) {
            const pos = update.state.selection.main.head;
            const ln = update.state.doc.lineAt(pos);
            cbRef.current.onCursor?.(ln.number, pos - ln.from + 1);
            if (showSignatureHelp) {
              const src = update.state.doc.toString();
              const syms = extractProjectSymbols([src, ...cbRef.current.extraSources]);
              setSigHelp(getSignatureHelpAt(src, pos, syms));
            }
          }
        }),
      ],
    });

    const view = new EditorView({ state, parent: hostRef.current });
    viewRef.current = view;
    if (editorRef) editorRef.current = view;

    return () => {
      view.destroy();
      viewRef.current = null;
      if (editorRef) editorRef.current = null;
    };
  }, []);

  // Sync external value changes (e.g. tab switch / reset / example load)
  useEffect(() => {
    const view = viewRef.current;
    if (!view) return;
    const current = view.state.doc.toString();
    if (current !== value) {
      view.dispatch({ changes: { from: 0, to: current.length, insert: value } });
    }
  }, [value]);

  // Toggle Vim mode dynamically
  useEffect(() => {
    const view = viewRef.current;
    if (!view) return;
    view.dispatch({ effects: vimComp.current.reconfigure(vimMode ? vim() : []) });
  }, [vimMode]);

  // Toggle readOnly dynamically
  useEffect(() => {
    const view = viewRef.current;
    if (!view) return;
    view.dispatch({ effects: roComp.current.reconfigure(EditorState.readOnly.of(readOnly)) });
  }, [readOnly]);

  // Push diagnostics
  useEffect(() => {
    const view = viewRef.current;
    if (!view) return;
    view.dispatch(setDiagnostics(view.state, diagnostics));
  }, [diagnostics]);

  return (
    <div className={`flex flex-col min-h-0 ${className}`}>
      {showSignatureHelp && sigHelp && (
        <div
          className="flex flex-wrap items-center gap-x-3 gap-y-1 px-3 py-1.5 text-xs border-b"
          style={{
            background: 'var(--surface)',
            borderColor: 'var(--border)',
            color: 'var(--secondary)',
            fontFamily: 'var(--font-code)',
          }}
        >
          <span>
            <strong style={{ color: 'var(--syntax-function)' }}>{sigHelp.name}</strong>(
            {sigHelp.params.map((p, i) => (
              <React.Fragment key={i}>
                {i > 0 && ', '}
                <span
                  style={
                    i === sigHelp.activeParam
                      ? { color: 'var(--accent)', fontWeight: 700, textDecoration: 'underline' }
                      : undefined
                  }
                >
                  {p}
                </span>
              </React.Fragment>
            ))}
            ){sigHelp.returnType && <span style={{ color: 'var(--cyan)' }}>: {sigHelp.returnType}</span>}
          </span>
          {sigHelp.description && (
            <span className="font-ui truncate max-w-md" style={{ color: 'var(--muted)' }}>
              {sigHelp.description}
            </span>
          )}
        </div>
      )}
      <div ref={hostRef} className="flex-1 min-h-0 overflow-hidden" style={{ minHeight }} />
    </div>
  );
}
