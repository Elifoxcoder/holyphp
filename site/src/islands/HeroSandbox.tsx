import React, { useState } from 'react';
import { Copy, Check, Play, ArrowUpRight, Terminal, FileCode } from 'lucide-react';
import CodeEditor from '@/editor/CodeEditor';
import { appStore } from '@/lib/appStore';
import { bridge } from '@/lib/bridge';

const HERO_CODE = `// Compiled straight to native machine code
function greet(string $name, int $year): string {
    return "Hello, {$name}! Built with HolyPHP in {$year}.";
}

$msg = greet("Ada", 2026);
echo $msg . "\\n";
echo "Bytes: " . strlen($msg) . "\\n";`;

const HERO_CMD = `$ hphp check hello.hphp
OK (types and borrows check)

$ hphp build hello.hphp -o hello
built ./hello (native ELF64, 14 ms)

$ ./hello
Hello, Ada! Built with HolyPHP in 2026.
Bytes: 40`;

export default function HeroSandbox() {
  const [tab, setTab] = useState<'code' | 'cmd'>('code');
  const [code, setCode] = useState(HERO_CODE);
  const [copied, setCopied] = useState(false);
  const [running, setRunning] = useState(false);
  const [output, setOutput] = useState('Hello, Ada! Built with HolyPHP in 2026.\nBytes: 40');
  const [outState, setOutState] = useState<'sample' | 'ok' | 'err'>('sample');
  const [elapsed, setElapsed] = useState<number | null>(null);

  function copy() {
    navigator.clipboard?.writeText(tab === 'code' ? code : HERO_CMD);
    setCopied(true);
    setTimeout(() => setCopied(false), 1500);
  }

  async function execute() {
    setRunning(true);
    setOutState('sample');
    const t0 = performance.now();
    try {
      const res = await fetch('/api/run', {
        method: 'POST',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ code, filename: 'main.hphp' }),
      });
      const data = await res.json().catch(() => ({}));
      setElapsed(Math.round(performance.now() - t0));
      if (res.status === 401 || data.authRequired) {
        appStore.requireAuth('Log in to compile and run on the sandboxed server.', execute);
        return;
      }
      if (data.success) {
        setOutput(data.output || '(no output)');
        setOutState('ok');
        appStore.markCompiled();
      } else {
        setOutput(data.error || 'Execution failed.');
        setOutState('err');
      }
    } catch (e: any) {
      setOutput('Network error: ' + e.message);
      setOutState('err');
    } finally {
      setRunning(false);
    }
  }

  function onRun() {
    if (!appStore.getSnapshot().user) {
      appStore.requireAuth('Log in to compile and run on the sandboxed server.', execute);
      return;
    }
    execute();
  }

  return (
    <div
      className="rounded-[var(--radius-lg)] border overflow-hidden flex flex-col"
      style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
    >
      {/* Window chrome */}
      <div
        className="flex items-center justify-between gap-2 px-3 py-2 border-b"
        style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}
      >
        <div className="flex items-center gap-1">
          <button
            type="button"
            onClick={() => setTab('code')}
            className="inline-flex items-center gap-1.5 px-2.5 py-1 rounded text-xs font-code cursor-pointer transition-colors"
            style={{
              background: tab === 'code' ? 'var(--editor)' : 'transparent',
              color: tab === 'code' ? 'var(--text)' : 'var(--muted)',
              border: tab === 'code' ? '1px solid var(--border)' : '1px solid transparent',
            }}
          >
            <FileCode size={12} style={{ color: tab === 'code' ? 'var(--accent)' : undefined }} />
            main.hphp
          </button>
          <button
            type="button"
            onClick={() => setTab('cmd')}
            className="inline-flex items-center gap-1.5 px-2.5 py-1 rounded text-xs font-code cursor-pointer transition-colors"
            style={{
              background: tab === 'cmd' ? 'var(--editor)' : 'transparent',
              color: tab === 'cmd' ? 'var(--text)' : 'var(--muted)',
              border: tab === 'cmd' ? '1px solid var(--border)' : '1px solid transparent',
            }}
          >
            <Terminal size={12} style={{ color: tab === 'cmd' ? 'var(--cyan)' : undefined }} />
            Command
          </button>
        </div>
        <div className="flex items-center gap-1.5">
          <button
            type="button"
            onClick={copy}
            className="inline-flex items-center gap-1 px-2 py-1 rounded border text-[11px] cursor-pointer"
            style={{ borderColor: 'var(--border)', color: 'var(--secondary)', background: 'var(--surface)' }}
          >
            {copied ? <Check size={12} style={{ color: 'var(--accent)' }} /> : <Copy size={12} />}
            {copied ? 'Copied' : 'Copy'}
          </button>
          {tab === 'code' && (
            <button
              type="button"
              onClick={onRun}
              disabled={running}
              className="inline-flex items-center gap-1 px-2.5 py-1 rounded text-[11px] font-semibold cursor-pointer disabled:opacity-60"
              style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
            >
              <Play size={11} />
              {running ? 'Running…' : 'Run'}
            </button>
          )}
        </div>
      </div>

      {/* Editor or command */}
      {tab === 'code' ? (
        <div className="h-[235px]">
          <CodeEditor value={code} onChange={setCode} onRun={onRun} minHeight="235px" />
        </div>
      ) : (
        <pre
          className="h-[235px] m-0 p-4 text-[13px] leading-relaxed overflow-auto font-code"
          style={{ background: 'var(--editor)', color: 'var(--text)' }}
        >
          {HERO_CMD}
        </pre>
      )}

      {/* Output + handoff */}
      <div className="border-t px-4 py-3" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
        <div className="flex items-center justify-between gap-2 mb-1.5">
          <span
            className="text-[10px] font-semibold uppercase tracking-wider"
            style={{ color: outState === 'ok' ? 'var(--accent)' : outState === 'err' ? 'var(--error)' : 'var(--muted)' }}
          >
            {outState === 'ok'
              ? `Compiled output${elapsed !== null ? ` · ${elapsed} ms` : ''}`
              : outState === 'err'
              ? 'Compiler / runtime error'
              : 'Example output'}
          </span>
          <button
            type="button"
            onClick={() => bridge.sendToPlayground({ code, filename: 'hello.hphp', autoRun: true })}
            className="inline-flex items-center gap-1 text-[11px] font-medium cursor-pointer hover:underline"
            style={{ color: 'var(--cyan)' }}
          >
            Send to Playground
            <ArrowUpRight size={12} />
          </button>
        </div>
        <pre
          className="m-0 text-xs font-code whitespace-pre-wrap break-words"
          style={{ color: outState === 'err' ? 'var(--error)' : 'var(--secondary)' }}
        >
          {output}
        </pre>
      </div>
    </div>
  );
}
