import React, { useRef, useState } from 'react';
import { Play, RotateCcw, ArrowUpRight, ArrowLeft, ArrowRight, Check, Lightbulb, ChevronDown, ChevronRight, Sparkles, Compass, AlertTriangle, Wrench, Target } from 'lucide-react';
import type { Lesson } from '@/content/lessons/types';
import CodeEditor from '@/editor/CodeEditor';
import HphpCodeBlock from '@/editor/HphpCodeBlock';
import { appStore } from '@/lib/appStore';
import { useAppState } from '@/lib/useAppState';
import { bridge } from '@/lib/bridge';
import { CompilationPipelineVisualizer, OwnershipMoveVisualizer, BorrowStateVisualizer } from './Visualizers';

export interface LessonWorkspaceProps {
  lesson: Lesson;
  unitLessons: Array<{ slug: string; title: string; lessonNum: number; exerciseId: string; isMiniApp?: boolean }>;
  prevHref?: string;
  nextHref?: string;
  lessonIndex: number;
  totalLessons: number;
}

function renderInline(text: string): React.ReactNode {
  const s = String(text);
  const out: React.ReactNode[] = [];
  let i = 0;
  let key = 0;
  let buf = '';

  const flush = () => {
    if (buf) {
      out.push(<React.Fragment key={key++}>{buf}</React.Fragment>);
      buf = '';
    }
  };

  while (i < s.length) {
    // 1. Inline code span `...` (preserves literal * inside code)
    if (s[i] === '`') {
      const end = s.indexOf('`', i + 1);
      if (end > i + 1) {
        flush();
        out.push(
          <code
            key={key++}
            className="font-code text-[0.88em] px-1.5 py-0.5 rounded border"
            style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--cyan)' }}
          >
            {s.slice(i + 1, end)}
          </code>
        );
        i = end + 1;
        continue;
      }
    }

    // 2. Bold span **...** (recursively renders nested `code` or *italic*)
    if (s[i] === '*' && s[i + 1] === '*') {
      const end = s.indexOf('**', i + 2);
      if (end > i + 2 && s[i + 2] !== ' ') {
        flush();
        out.push(
          <strong key={key++} style={{ color: 'var(--text)', fontWeight: 600 }}>
            {renderInline(s.slice(i + 2, end))}
          </strong>
        );
        i = end + 2;
        continue;
      }
    }

    // 3. Italic span *...* (non-space inner edges so math `*` stays literal)
    if (s[i] === '*' && s[i + 1] !== '*' && s[i + 1] !== ' ' && s[i + 1] !== undefined) {
      const end = s.indexOf('*', i + 1);
      if (end > i + 1 && s[end - 1] !== ' ') {
        flush();
        out.push(<em key={key++}>{renderInline(s.slice(i + 1, end))}</em>);
        i = end + 1;
        continue;
      }
    }

    buf += s[i++];
  }

  flush();
  return out;
}

export default function LessonWorkspace({
  lesson,
  unitLessons,
  prevHref,
  nextHref,
  lessonIndex,
  totalLessons,
}: LessonWorkspaceProps) {
  const state = useAppState();
  const editorSectionRef = useRef<HTMLElement | null>(null);
  const [code, setCode] = useState(lesson.exercise.starterCode);
  const [outTab, setOutTab] = useState<'output' | 'hint'>('output');
  const [showSolution, setShowSolution] = useState(false);
  const [output, setOutput] = useState(lesson.exercise.sampleOutput || 'Edit the code and click Run to see what happens.');
  const [outStatus, setOutStatus] = useState<'idle' | 'ok' | 'err' | 'passed'>('idle');
  const [running, setRunning] = useState(false);
  const [ms, setMs] = useState<number | null>(null);

  // Quiz state
  const [quizChoice, setQuizChoice] = useState<number | null>(null);
  const [quizAttempts, setQuizAttempts] = useState(0);

  const isDone = state.progress.exercises.includes(lesson.exercise.id);

  async function execute() {
    setRunning(true);
    setOutTab('output');
    const t0 = performance.now();
    try {
      const res = await fetch('/api/run', {
        method: 'POST',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ code, filename: lesson.exercise.filename }),
      });
      const data = await res.json().catch(() => ({}));
      setMs(Math.round(performance.now() - t0));
      if (res.status === 401 || data.authRequired) {
        appStore.requireAuth('Log in to compile and check your exercise on the server.', execute);
        return;
      }
      if (data.success) {
        const out = String(data.output || '');
        setOutput(out || '(no output)');
        appStore.markCompiled();
        if (!lesson.exercise.expectedOutput || out.includes(lesson.exercise.expectedOutput)) {
          setOutStatus('passed');
          appStore.markExerciseDone(lesson.exercise.id);
        } else {
          setOutStatus('ok');
        }
      } else {
        setOutput(data.error || 'Compilation failed.');
        setOutStatus('err');
      }
    } catch (e: any) {
      setOutput('Network error: ' + e.message);
      setOutStatus('err');
    } finally {
      setRunning(false);
    }
  }

  function run() {
    if (!appStore.getSnapshot().user) {
      appStore.requireAuth('Log in to compile and check your exercise on the server.', execute);
      return;
    }
    execute();
  }

  function answerQuiz(idx: number) {
    if (!lesson.quiz) return;
    const nextAttempts = quizAttempts + 1;
    setQuizAttempts(nextAttempts);
    setQuizChoice(idx);
    if (idx === lesson.quiz.answer) {
      appStore.markQuizDone(lesson.quiz.id, nextAttempts === 1);
    }
  }

  return (
    <div className="flex flex-col flex-1 min-h-0 overflow-hidden">
      {/* 3-pane workspace */}
      <div className="flex-1 min-h-0 grid lg:grid-cols-[220px_minmax(0,1fr)_minmax(360px,44%)] overflow-y-auto lg:overflow-hidden">
        {/* Left Unit Sidebar */}
        <aside className="hidden lg:flex flex-col border-r overflow-y-auto p-3" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          <a href="/learn/" className="text-[11px] font-code uppercase tracking-wider px-2 py-1.5 mb-2 no-underline" style={{ color: 'var(--muted)' }}>
            ← All units
          </a>
          <div className="px-2 text-xs font-semibold mb-2" style={{ color: 'var(--text)' }}>
            Unit {String(lesson.unitNum).padStart(2, '0')} · {lesson.unitTitle}
          </div>
          <div className="space-y-0.5">
            {unitLessons.map((ul) => {
              const active = ul.slug === lesson.slug;
              const done = state.progress.exercises.includes(ul.exerciseId);
              return (
                <a
                  key={ul.slug}
                  href={`/learn/${lesson.unitSlug}/${ul.slug}/`}
                  className="flex items-center gap-2 px-2.5 py-2 rounded-[var(--radius-sm)] text-xs no-underline"
                  style={{
                    background: active ? 'var(--accent-soft)' : 'transparent',
                    color: active ? 'var(--accent)' : 'var(--secondary)',
                    fontWeight: active ? 600 : 400,
                  }}
                >
                  <span className="w-4 shrink-0 text-center font-code text-[10px]" style={{ color: done ? 'var(--accent)' : 'var(--muted)' }}>
                    {done ? '✓' : ul.lessonNum}
                  </span>
                  <span className="truncate flex-1">{ul.title}</span>
                  {ul.isMiniApp && (
                    <span
                      className="shrink-0 px-1.5 py-0.5 rounded text-[9px] font-code uppercase tracking-wide"
                      style={{ background: 'color-mix(in srgb, var(--cyan) 14%, transparent)', color: 'var(--cyan)' }}
                    >
                      App
                    </span>
                  )}
                </a>
              );
            })}
          </div>
        </aside>

        {/* Center Prose + Visualizer + Quiz */}
        <article className="lg:overflow-y-auto px-5 sm:px-8 py-6 border-b lg:border-b-0 lg:border-r" style={{ borderColor: 'var(--border)' }}>
          <div className="flex items-center gap-2 text-xs font-code mb-2" style={{ color: 'var(--cyan)' }}>
            <span>{String(lesson.unitNum).padStart(2, '0')}.{String(lesson.lessonNum).padStart(2, '0')}</span>
            <span style={{ color: 'var(--muted)' }}>·</span>
            <span style={{ color: 'var(--muted)' }}>{lesson.duration}</span>
            {lesson.isMiniApp && (
              <span
                className="ml-1 inline-flex items-center gap-1 px-2 py-0.5 rounded-full text-[10px] font-semibold"
                style={{ background: 'color-mix(in srgb, var(--cyan) 15%, transparent)', color: 'var(--cyan)' }}
              >
                <Wrench size={10} /> Mini-App
              </span>
            )}
            {isDone && (
              <span className="ml-1 inline-flex items-center gap-1 px-2 py-0.5 rounded-full text-[10px]" style={{ background: 'var(--accent-soft)', color: 'var(--accent)' }}>
                <Check size={10} /> Completed
              </span>
            )}
          </div>
          <h1 className="text-2xl sm:text-3xl font-bold tracking-tight m-0">{lesson.title}</h1>
          <p className="text-sm mt-2 mb-4" style={{ color: 'var(--secondary)' }}>{renderInline(lesson.summary)}</p>

          {/* Why this matters */}
          <div
            className="rounded-[var(--radius-md)] border border-l-[3px] px-4 py-3 mb-6"
            style={{
              background: 'var(--surface)',
              borderColor: 'var(--border)',
              borderLeftColor: 'var(--accent)',
            }}
          >
            <div className="flex items-center gap-1.5 text-[11px] font-semibold uppercase tracking-wider mb-1" style={{ color: 'var(--accent)' }}>
              <Compass size={12} /> Why this matters
            </div>
            <p className="text-sm leading-relaxed m-0" style={{ color: 'var(--text)' }}>
              {renderInline(lesson.whyItMatters)}
            </p>
          </div>

          {/* Interactive Mental-Model Visualizer */}
          {lesson.visualizer && (
            <div className="mb-6">
              {lesson.visualizer === 'compilation-pipeline' && <CompilationPipelineVisualizer />}
              {lesson.visualizer === 'ownership-move' && <OwnershipMoveVisualizer />}
              {lesson.visualizer === 'borrow-checker' && <BorrowStateVisualizer />}
            </div>
          )}

          {/* Explanation sections */}
          <div className="space-y-6">
            {lesson.explanation.map((sec) => (
              <section key={sec.heading}>
                <h2 className="text-lg font-semibold mb-2.5 mt-0">{sec.heading}</h2>
                {sec.paragraphs.map((p, i) => (
                  <p key={i} className="text-sm leading-relaxed mb-3" style={{ color: 'var(--secondary)' }}>{renderInline(p)}</p>
                ))}
                {sec.bullets && (
                  <ul className="list-disc pl-5 space-y-1.5 text-sm mb-3" style={{ color: 'var(--secondary)' }}>
                    {sec.bullets.map((b, i) => <li key={i}>{renderInline(b)}</li>)}
                  </ul>
                )}
                {sec.codeExample && (
                  <HphpCodeBlock
                    code={sec.codeExample.code}
                    caption={sec.codeExample.caption}
                    output={sec.codeExample.output}
                    onTry={sec.codeExample.tryable === false ? undefined : (snippet) => setCode(snippet)}
                  />
                )}
                {!sec.codeExample && sec.codeNote && (
                  <HphpCodeBlock code={sec.codeNote} showLineNumbers={false} compact />
                )}
                {sec.callout && (
                  <div
                    className="mt-3 rounded-[var(--radius-sm)] border px-3.5 py-3 text-xs leading-relaxed"
                    style={{
                      background:
                        sec.callout.kind === 'watch-out'
                          ? 'color-mix(in srgb, var(--warning) 10%, var(--surface))'
                          : sec.callout.kind === 'tip'
                          ? 'color-mix(in srgb, var(--cyan) 9%, var(--surface))'
                          : 'color-mix(in srgb, var(--accent) 9%, var(--surface))',
                      borderColor:
                        sec.callout.kind === 'watch-out'
                          ? 'color-mix(in srgb, var(--warning) 35%, var(--border))'
                          : sec.callout.kind === 'tip'
                          ? 'color-mix(in srgb, var(--cyan) 35%, var(--border))'
                          : 'color-mix(in srgb, var(--accent) 35%, var(--border))',
                      color: 'var(--text)',
                    }}
                  >
                    <div
                      className="flex items-center gap-1.5 font-semibold mb-1"
                      style={{
                        color:
                          sec.callout.kind === 'watch-out'
                            ? 'var(--warning)'
                            : sec.callout.kind === 'tip'
                            ? 'var(--cyan)'
                            : 'var(--accent)',
                      }}
                    >
                      {sec.callout.kind === 'watch-out' ? <AlertTriangle size={12} /> : sec.callout.kind === 'tip' ? <Sparkles size={12} /> : <Lightbulb size={12} />}
                      {sec.callout.title}
                    </div>
                    <div style={{ color: 'var(--secondary)' }}>{renderInline(sec.callout.body)}</div>
                  </div>
                )}
              </section>
            ))}
          </div>

          {/* Your Turn: Exercise / Mini-App card */}
          <section
            className="mt-8 rounded-[var(--radius-md)] border border-l-[3px] p-4"
            style={{
              background: 'var(--surface)',
              borderColor: 'color-mix(in srgb, var(--cyan) 40%, var(--border))',
              borderLeftColor: 'var(--cyan)',
            }}
          >
            <div className="flex flex-wrap items-center justify-between gap-2 mb-2.5">
              <div className="flex items-center gap-2 text-sm font-semibold" style={{ color: 'var(--cyan)' }}>
                {lesson.isMiniApp ? <Wrench size={14} /> : <Target size={14} />}
                <span>{lesson.isMiniApp ? 'Your Turn: Mini-App' : 'Your Turn: Exercise'}</span>
                <code
                  className="font-code text-[11px] font-normal px-1.5 py-0.5 rounded border"
                  style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
                >
                  {lesson.exercise.filename}
                </code>
              </div>
              <button
                type="button"
                onClick={() => editorSectionRef.current?.scrollIntoView({ behavior: 'smooth', block: 'start' })}
                className="inline-flex items-center gap-1 px-2.5 py-1 rounded text-[11px] font-semibold cursor-pointer"
                style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
              >
                <Play size={10} /> Jump to Editor
              </button>
            </div>

            <p className="text-sm leading-relaxed m-0 mb-3" style={{ color: 'var(--text)' }}>
              {renderInline(lesson.exercise.goal)}
            </p>

            {lesson.isMiniApp && lesson.miniAppSteps && lesson.miniAppSteps.length > 0 && (
              <div className="mb-3 pt-3 border-t" style={{ borderColor: 'var(--border)' }}>
                <div className="text-[11px] font-semibold uppercase tracking-wider mb-2" style={{ color: 'var(--muted)' }}>
                  Build it step by step
                </div>
                <ol className="list-decimal pl-5 space-y-1.5 text-xs leading-relaxed m-0" style={{ color: 'var(--secondary)' }}>
                  {lesson.miniAppSteps.map((step, idx) => (
                    <li key={idx}>{renderInline(step)}</li>
                  ))}
                </ol>
              </div>
            )}

            {lesson.exercise.expectedOutput && (
              <div
                className="rounded-[var(--radius-sm)] border px-3 py-2"
                style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}
              >
                <div className="text-[10px] font-code uppercase tracking-wider mb-1" style={{ color: 'var(--muted)' }}>
                  Expected output
                </div>
                <pre className="m-0 font-code text-xs whitespace-pre-wrap break-words" style={{ color: 'var(--accent)' }}>
                  {lesson.exercise.expectedOutput}
                </pre>
              </div>
            )}
          </section>

          {/* Collapsible Sample Solution & Walkthrough */}
          <section
            className="mt-3 rounded-[var(--radius-md)] border overflow-hidden"
            style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
          >
            <button
              type="button"
              onClick={() => setShowSolution((v) => !v)}
              className="w-full flex items-center justify-between gap-2 px-4 py-3 text-left text-sm font-semibold cursor-pointer"
              style={{ background: 'var(--raised)', color: 'var(--text)' }}
            >
              <span className="inline-flex items-center gap-2">
                {showSolution ? <ChevronDown size={15} style={{ color: 'var(--accent)' }} /> : <ChevronRight size={15} style={{ color: 'var(--accent)' }} />}
                Sample Solution &amp; Walkthrough
              </span>
              <span className="text-[11px] font-normal" style={{ color: 'var(--muted)' }}>
                {showSolution ? 'Hide' : `Show solution for ${lesson.exercise.filename}`}
              </span>
            </button>
            {showSolution && (
              <div className="p-4 border-t" style={{ borderColor: 'var(--border)' }}>
                <p className="text-xs m-0 mb-2" style={{ color: 'var(--secondary)' }}>
                  Stuck or want to compare approaches? Here is one clean way to solve this lesson. Try changing values after loading it!
                </p>
                <HphpCodeBlock
                  code={lesson.exercise.solutionCode}
                  caption={`${lesson.exercise.filename} (sample solution)`}
                  output={lesson.exercise.expectedOutput}
                  onTry={(snippet) => setCode(snippet)}
                />
                {lesson.solutionWalkthrough && lesson.solutionWalkthrough.length > 0 && (
                  <div className="mt-3">
                    <div className="text-xs font-semibold mb-2" style={{ color: 'var(--text)' }}>How this solution works</div>
                    <ol className="list-decimal pl-5 space-y-1.5 text-xs leading-relaxed m-0" style={{ color: 'var(--secondary)' }}>
                      {lesson.solutionWalkthrough.map((item, idx) => (
                        <li key={idx}>{renderInline(item)}</li>
                      ))}
                    </ol>
                  </div>
                )}
              </div>
            )}
          </section>

          {/* Quiz */}
          {lesson.quiz && (
            <section className="mt-8 rounded-[var(--radius-md)] border p-4" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
              <div className="text-sm font-semibold mb-3">{renderInline(lesson.quiz.question)}</div>
              <div className="space-y-2">
                {lesson.quiz.options.map((opt, idx) => {
                  const chosen = quizChoice === idx;
                  const right = idx === lesson.quiz!.answer;
                  return (
                    <button
                      key={idx}
                      type="button"
                      onClick={() => answerQuiz(idx)}
                      className="w-full text-left px-3 py-2 rounded-[var(--radius-sm)] border text-xs cursor-pointer transition-colors"
                      style={{
                        background: chosen ? (right ? 'var(--accent-soft)' : 'color-mix(in srgb, var(--error) 14%, transparent)') : 'var(--bg)',
                        borderColor: chosen ? (right ? 'var(--accent)' : 'var(--error)') : 'var(--border)',
                        color: 'var(--text)',
                      }}
                    >
                      {renderInline(opt)}
                    </button>
                  );
                })}
              </div>
              {quizChoice !== null && (
                <div
                  className="mt-3 px-3 py-2 rounded text-xs"
                  style={{
                    background: quizChoice === lesson.quiz.answer ? 'var(--accent-soft)' : 'color-mix(in srgb, var(--error) 12%, transparent)',
                    color: quizChoice === lesson.quiz.answer ? 'var(--accent)' : 'var(--error)',
                  }}
                >
                  {quizChoice === lesson.quiz.answer ? <>Correct — {renderInline(lesson.quiz.explanation)}</> : 'Not quite — try another option.'}
                </div>
              )}
            </section>
          )}
        </article>

        {/* Right CM6 Sandbox Pane */}
        <section ref={editorSectionRef} className="flex flex-col min-h-[420px] lg:min-h-0" style={{ background: 'var(--editor)' }}>
          <div className="flex items-center justify-between gap-2 px-3 py-2 border-b shrink-0" style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}>
            <span className="font-code text-xs" style={{ color: 'var(--text)' }}>{lesson.exercise.filename}</span>
            <div className="flex items-center gap-1.5">
              <button
                type="button"
                onClick={() => setCode(lesson.exercise.starterCode)}
                className="inline-flex items-center gap-1 px-2 py-1 rounded border text-[11px] cursor-pointer"
                style={{ borderColor: 'var(--border)', color: 'var(--secondary)' }}
                title="Reset starter code"
              >
                <RotateCcw size={11} /> Reset
              </button>
              <button
                type="button"
                onClick={() => setCode(lesson.exercise.solutionCode)}
                className="px-2 py-1 rounded border text-[11px] cursor-pointer"
                style={{ borderColor: 'var(--border)', color: 'var(--muted)' }}
                title="Load solution"
              >
                Solution
              </button>
              {!lesson.exercise.readonly && (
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

          <div className="px-3.5 py-2 border-b text-xs shrink-0" style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--secondary)' }}>
            <strong style={{ color: 'var(--text)' }}>Task:</strong> {renderInline(lesson.exercise.goal)}
          </div>

          <div className="flex-1 min-h-[220px] overflow-hidden">
            <CodeEditor
              value={code}
              onChange={setCode}
              onRun={lesson.exercise.readonly ? undefined : run}
              readOnly={lesson.exercise.readonly}
              showSignatureHelp
              minHeight="220px"
            />
          </div>

          <div className="border-t h-44 shrink-0 flex flex-col" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="flex items-center justify-between px-3 py-1.5 border-b" style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}>
              <div className="flex items-center gap-1">
                <button
                  type="button"
                  onClick={() => setOutTab('output')}
                  className="px-2.5 py-0.5 rounded text-xs font-medium cursor-pointer"
                  style={{ color: outTab === 'output' ? 'var(--accent)' : 'var(--muted)', background: outTab === 'output' ? 'var(--surface)' : 'transparent' }}
                >
                  Output {ms !== null ? `· ${ms}ms` : ''}
                </button>
                <button
                  type="button"
                  onClick={() => setOutTab('hint')}
                  className="inline-flex items-center gap-1 px-2.5 py-0.5 rounded text-xs font-medium cursor-pointer"
                  style={{ color: outTab === 'hint' ? 'var(--warning)' : 'var(--muted)', background: outTab === 'hint' ? 'var(--surface)' : 'transparent' }}
                >
                  <Lightbulb size={11} /> Hint
                </button>
              </div>
              <button
                type="button"
                onClick={() => bridge.sendToPlayground({ code, filename: lesson.exercise.filename, autoRun: true })}
                className="inline-flex items-center gap-1 text-[11px] font-medium cursor-pointer hover:underline"
                style={{ color: 'var(--cyan)' }}
              >
                Send to Playground <ArrowUpRight size={12} />
              </button>
            </div>
            <div className="flex-1 overflow-y-auto p-3">
              {outTab === 'output' ? (
                <>
                  {outStatus === 'passed' && (
                    <div className="mb-2 text-xs font-semibold flex items-center gap-1.5" style={{ color: 'var(--accent)' }}>
                      <Check size={14} /> Exercise passed! +20 XP
                    </div>
                  )}
                  <pre className="m-0 text-xs font-code whitespace-pre-wrap break-words" style={{ color: outStatus === 'err' ? 'var(--error)' : 'var(--text)' }}>
                    {output}
                  </pre>
                </>
              ) : (
                <p className="text-xs leading-relaxed m-0" style={{ color: 'var(--secondary)' }}>
                  {renderInline(lesson.exercise.hint)}
                </p>
              )}
            </div>
          </div>
        </section>
      </div>

      {/* Bottom Sticky Lesson Navigation */}
      <footer className="h-12 shrink-0 border-t px-4 flex items-center justify-between text-xs" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
        {prevHref ? (
          <a href={prevHref} className="inline-flex items-center gap-1.5 no-underline" style={{ color: 'var(--secondary)' }}>
            <ArrowLeft size={13} /> Previous
          </a>
        ) : <span />}
        <span className="font-code tabular-nums" style={{ color: 'var(--muted)' }}>
          {lessonIndex} of {totalLessons}
        </span>
        {nextHref ? (
          <a href={nextHref} className="inline-flex items-center gap-1.5 font-semibold no-underline" style={{ color: 'var(--accent)' }}>
            Next <ArrowRight size={13} />
          </a>
        ) : (
          <a href="/playground/" className="inline-flex items-center gap-1.5 font-semibold no-underline" style={{ color: 'var(--accent)' }}>
            Open Playground <ArrowRight size={13} />
          </a>
        )}
      </footer>
    </div>
  );
}
