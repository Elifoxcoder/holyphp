import React, { useState } from 'react';
import { Play, RotateCcw, Copy, Check, ArrowUpRight } from 'lucide-react';
import CodeEditor from '@/editor/CodeEditor';
import { appStore } from '@/lib/appStore';
import { bridge } from '@/lib/bridge';

export interface SandboxSnippetProps {
  filename?: string;
  initialCode: string;
  sampleOutput?: string;
  readOnly?: boolean;
}

export default function SandboxSnippet({
  filename = 'example.hphp',
  initialCode,
  sampleOutput = '',
  readOnly = false,
}: SandboxSnippetProps) {
  const [code, setCode] = useState(initialCode);
  const [copied, setCopied] = useState(false);
  const [running, setRunning] = useState(false);
  const [output, setOutput] = useState(sampleOutput);
  const [mode, setMode] = useState<'sample' | 'ok' | 'err'>('sample');
  const [ms, setMs] = useState<number | null>(null);

  async function execute() {
    setRunning(true);
    const t0 = performance.now();
    try {
      const res = await fetch('/api/run', {
        method: 'POST',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ code, filename }),
      });
      const data = await res.json().catch(() => ({}));
      setMs(Math.round(performance.now() - t0));
      if (res.status === 401 || data.authRequired) {
        appStore.requireAuth('Log in to run this example on the online compiler.', execute);
        return;
      }
      if (data.success) {
        setOutput(data.output || '(no output)');
        setMode('ok');
        appStore.markCompiled();
      } else {
        setOutput(data.error || 'Execution failed.');
        setMode('err');
      }
    } catch (e: any) {
      setOutput('Network error: ' + e.message);
      setMode('err');
    } finally {
      setRunning(false);
    }
  }

  function run() {
    if (!appStore.getSnapshot().user) {
      appStore.requireAuth('Log in to run this example on the online compiler.', execute);
      return;
    }
    execute();
  }

  const height = Math.min(340, Math.max(100, initialCode.split('\n').length * 24 + 32));

  return (
    <div className="rounded-[var(--radius-md)] border overflow-hidden my-4" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
      <div className="flex items-center justify-between gap-2 px-3 py-2 border-b" style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}>
        <span className="font-code text-xs" style={{ color: 'var(--secondary)' }}>{filename}</span>
        <div className="flex items-center gap-1.5">
          {!readOnly && code !== initialCode && (
            <button
              type="button"
              onClick={() => setCode(initialCode)}
              className="inline-flex items-center gap-1 px-2 py-1 rounded border text-[11px] cursor-pointer"
              style={{ borderColor: 'var(--border)', color: 'var(--secondary)' }}
            >
              <RotateCcw size={11} /> Reset
            </button>
          )}
          <button
            type="button"
            onClick={() => { navigator.clipboard?.writeText(code); setCopied(true); setTimeout(() => setCopied(false), 1500); }}
            className="inline-flex items-center gap-1 px-2 py-1 rounded border text-[11px] cursor-pointer"
            style={{ borderColor: 'var(--border)', color: 'var(--secondary)' }}
          >
            {copied ? <Check size={11} style={{ color: 'var(--accent)' }} /> : <Copy size={11} />}
            {copied ? 'Copied' : 'Copy'}
          </button>
          {!readOnly && (
            <button
              type="button"
              onClick={run}
              disabled={running}
              className="inline-flex items-center gap-1 px-2.5 py-1 rounded text-[11px] font-semibold cursor-pointer"
              style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
            >
              <Play size={11} /> {running ? 'Running…' : 'Run'}
            </button>
          )}
        </div>
      </div>

      <div style={{ height }}>
        <CodeEditor value={code} onChange={setCode} onRun={readOnly ? undefined : run} readOnly={readOnly} minHeight={`${height}px`} />
      </div>

      {(output || !readOnly) && (
        <div className="border-t px-4 py-2.5" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          <div className="flex items-center justify-between gap-2">
            <span className="text-[10px] font-semibold uppercase tracking-wider" style={{ color: mode === 'ok' ? 'var(--accent)' : mode === 'err' ? 'var(--error)' : 'var(--muted)' }}>
              {mode === 'ok' ? `Output · ${ms} ms` : mode === 'err' ? 'Error' : output ? 'Example output' : 'Ready'}
            </span>
            {!readOnly && (
              <button
                type="button"
                onClick={() => bridge.sendToPlayground({ code, filename, autoRun: true })}
                className="inline-flex items-center gap-1 text-[11px] font-medium cursor-pointer hover:underline"
                style={{ color: 'var(--cyan)' }}
              >
                Send to Playground <ArrowUpRight size={12} />
              </button>
            )}
          </div>
          {output && (
            <pre className="m-0 mt-1.5 text-xs font-code whitespace-pre-wrap break-words" style={{ color: mode === 'err' ? 'var(--error)' : 'var(--secondary)' }}>
              {output}
            </pre>
          )}
        </div>
      )}
    </div>
  );
}
