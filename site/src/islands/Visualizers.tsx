import React, { useState } from 'react';
import { ArrowRight, CheckCircle2, AlertTriangle, Plus, Minus } from 'lucide-react';
import HphpCodeBlock from '@/editor/HphpCodeBlock';

export function CompilationPipelineVisualizer() {
  const stages = [
    {
      name: 'Source',
      cmd: 'main.hphp',
      desc: 'Plain UTF-8 HolyPHP source code that you write and read.',
      snippet: 'function add(int $a, int $b): int {\n    return $a + $b;\n}',
      isCode: true,
    },
    {
      name: 'Lex & Parse',
      cmd: 'AST',
      desc: 'Turns characters into tokens and a structured tree, catching typos and missing semicolons immediately.',
      snippet: 'FnDecl("add", params=[a:int, b:int], ret=int)\n  └─ Return(Binary(Add, Var("a"), Var("b")))',
      isCode: false,
    },
    {
      name: 'Type & Borrow Check',
      cmd: 'hphp check',
      desc: 'Verifies that every value has a matching type and that memory ownership rules have no conflicts.',
      snippet: 'OK: add(int, int): int\nOK: 0 borrow conflicts, 0 use-after-move errors',
      isCode: false,
    },
    {
      name: 'Native Codegen',
      cmd: '--emit=ir / asm',
      desc: 'Translates your code straight into real CPU machine instructions without an interpreter or GCC.',
      snippet: 'add:\n    leaq (%rdi,%rsi), %rax\n    ret',
      isCode: false,
    },
    {
      name: 'Binary',
      cmd: 'ld → ./app',
      desc: 'Bundles your machine code with the small static runtime into one fast standalone executable.',
      snippet: '$ ./app\n42   (runs straight on your CPU)',
      isCode: false,
    },
  ];
  const [idx, setIdx] = useState(0);
  const s = stages[idx];

  return (
    <div className="rounded-[var(--radius-md)] border p-4 dot-grid" style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}>
      <div className="flex flex-wrap items-center gap-1.5 mb-4">
        {stages.map((st, i) => (
          <React.Fragment key={st.name}>
            <button
              type="button"
              onClick={() => setIdx(i)}
              className="px-2.5 py-1.5 rounded-[var(--radius-sm)] border text-xs font-medium cursor-pointer transition-colors"
              style={{
                background: i === idx ? 'var(--accent-soft)' : 'var(--surface)',
                borderColor: i === idx ? 'var(--accent)' : 'var(--border)',
                color: i === idx ? 'var(--accent)' : 'var(--secondary)',
              }}
            >
              {st.name}
            </button>
            {i < stages.length - 1 && <ArrowRight size={12} style={{ color: 'var(--muted)' }} />}
          </React.Fragment>
        ))}
      </div>
      <div className="rounded-[var(--radius-sm)] border p-3.5" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
        <div className="flex items-center justify-between gap-2 mb-1.5">
          <strong className="text-sm">{s.name}</strong>
          <code className="text-[11px] px-2 py-0.5 rounded" style={{ background: 'var(--raised)', color: 'var(--cyan)' }}>{s.cmd}</code>
        </div>
        <p className="text-xs mb-3 m-0" style={{ color: 'var(--secondary)' }}>{s.desc}</p>
        {s.isCode ? (
          <HphpCodeBlock code={s.snippet} showCopy={false} showLineNumbers={false} compact />
        ) : (
          <pre className="m-0 mt-2 p-3 rounded text-xs font-code overflow-x-auto" style={{ background: 'var(--bg)', color: 'var(--text)' }}>{s.snippet}</pre>
        )}
      </div>
    </div>
  );
}

export function OwnershipMoveVisualizer() {
  const steps = [
    {
      title: 'Step 1 · Allocate owned value',
      code: '$a = new Locker("secret");',
      aState: 'Owner',
      bState: 'Empty',
      aColor: 'var(--accent)',
      bColor: 'var(--muted)',
      note: 'Exactly one variable ($a) owns the Locker value on the heap.',
      ok: true,
    },
    {
      title: 'Step 2 · Move ownership to $b',
      code: '$b = $a;   // ownership transfers',
      aState: 'Moved (invalid)',
      bState: 'Owner',
      aColor: 'var(--error)',
      bColor: 'var(--accent)',
      note: 'Responsibility transfers from $a to $b. No copy, no double-free possible.',
      ok: true,
    },
    {
      title: 'Step 3 · Using $a after move fails',
      code: 'echo $a->secret;  // compile-time error!',
      aState: 'Rejected by compiler',
      bState: 'Owner (frees at end)',
      aColor: 'var(--error)',
      bColor: 'var(--accent)',
      note: 'The compiler rejects reading $a before your binary ever runs. $b frees the value cleanly at scope exit.',
      ok: false,
    },
  ];
  const [step, setStep] = useState(0);
  const s = steps[step];

  return (
    <div className="rounded-[var(--radius-md)] border p-4 dot-grid" style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}>
      <div className="text-xs font-semibold mb-3" style={{ color: 'var(--text)' }}>{s.title}</div>
      <div className="grid grid-cols-2 gap-3 mb-3">
        <div className="rounded-[var(--radius-sm)] border p-3" style={{ background: 'var(--surface)', borderColor: s.aColor }}>
          <div className="font-code text-xs" style={{ color: 'var(--cyan)' }}>$a</div>
          <div className="text-xs font-semibold mt-1" style={{ color: s.aColor }}>{s.aState}</div>
        </div>
        <div className="rounded-[var(--radius-sm)] border p-3" style={{ background: 'var(--surface)', borderColor: step === 0 ? 'var(--border)' : s.bColor }}>
          <div className="font-code text-xs" style={{ color: 'var(--cyan)' }}>$b</div>
          <div className="text-xs font-semibold mt-1" style={{ color: s.bColor }}>{s.bState}</div>
        </div>
      </div>
      <HphpCodeBlock code={s.code} showCopy={false} showLineNumbers={false} compact />
      <p className="text-xs mb-3 mt-2" style={{ color: 'var(--secondary)' }}>{s.note}</p>
      <div className="flex items-center justify-between">
        <button
          type="button"
          onClick={() => setStep((v) => Math.max(0, v - 1))}
          disabled={step === 0}
          className="px-3 py-1 rounded border text-xs cursor-pointer disabled:opacity-40"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--text)' }}
        >
          ← Prev
        </button>
        <span className="font-code text-[11px]" style={{ color: 'var(--muted)' }}>Step {step + 1} / 3</span>
        <button
          type="button"
          onClick={() => setStep((v) => Math.min(2, v + 1))}
          disabled={step === 2}
          className="px-3 py-1 rounded border text-xs cursor-pointer disabled:opacity-40"
          style={{ background: 'var(--accent)', borderColor: 'var(--accent)', color: 'var(--on-accent)' }}
        >
          Next →
        </button>
      </div>
    </div>
  );
}

export function BorrowStateVisualizer() {
  const [readers, setReaders] = useState(2);
  const [writer, setWriter] = useState(false);

  const conflict = writer && readers > 0;

  return (
    <div className="rounded-[var(--radius-md)] border p-4 dot-grid" style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}>
      <div className="flex flex-wrap items-center justify-between gap-2 mb-3">
        <div className="flex items-center gap-2 text-xs font-semibold" style={{ color: conflict ? 'var(--error)' : 'var(--accent)' }}>
          {conflict ? <AlertTriangle size={14} /> : <CheckCircle2 size={14} />}
          {conflict
            ? 'Borrow conflict — cannot mix reader and writer'
            : writer
            ? 'Valid — 1 exclusive mutable borrow (&$x)'
            : readers > 0
            ? `Valid — ${readers} shared read borrow${readers > 1 ? 's' : ''}`
            : 'Valid — idle value (0 borrows)'}
        </div>
      </div>

      <div className="grid grid-cols-2 gap-3 mb-3">
        <div className="rounded-[var(--radius-sm)] border p-3" style={{ background: 'var(--surface)', borderColor: conflict ? 'var(--error)' : 'var(--border)' }}>
          <div className="text-[11px] uppercase tracking-wider" style={{ color: 'var(--muted)' }}>Shared readers</div>
          <div className="font-code text-xl font-bold mt-1">{readers}</div>
          <div className="flex gap-1.5 mt-2">
            <button type="button" onClick={() => setReaders((r) => Math.max(0, r - 1))} className="p-1.5 rounded border cursor-pointer" style={{ borderColor: 'var(--border)', background: 'var(--raised)' }} aria-label="Remove reader"><Minus size={12} /></button>
            <button type="button" onClick={() => setReaders((r) => Math.min(5, r + 1))} className="p-1.5 rounded border cursor-pointer" style={{ borderColor: 'var(--border)', background: 'var(--raised)' }} aria-label="Add reader"><Plus size={12} /></button>
          </div>
        </div>
        <div className="rounded-[var(--radius-sm)] border p-3" style={{ background: 'var(--surface)', borderColor: conflict ? 'var(--error)' : writer ? 'var(--warning)' : 'var(--border)' }}>
          <div className="text-[11px] uppercase tracking-wider" style={{ color: 'var(--muted)' }}>Mutable writer (&amp;mut $x)</div>
          <div className="font-code text-xl font-bold mt-1">{writer ? '1' : '0'}</div>
          <button
            type="button"
            onClick={() => setWriter((w) => !w)}
            className="mt-2 px-2.5 py-1 rounded border text-xs cursor-pointer"
            style={{
              background: writer ? 'color-mix(in srgb, var(--warning) 18%, transparent)' : 'var(--raised)',
              borderColor: writer ? 'var(--warning)' : 'var(--border)',
              color: writer ? 'var(--warning)' : 'var(--text)',
            }}
          >
            {writer ? 'Release writer' : 'Acquire writer'}
          </button>
        </div>
      </div>

      <p className="text-xs m-0" style={{ color: 'var(--secondary)' }}>
        Rule: any number of shared readers OR exactly one exclusive mutable writer at the same time — enforced at compile time.
      </p>
    </div>
  );
}
