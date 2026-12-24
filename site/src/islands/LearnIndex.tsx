import React from 'react';
import { Check, ArrowRight, Trophy, Sparkles } from 'lucide-react';
import type { Lesson } from '@/content/lessons/types';
import { useAppState } from '@/lib/useAppState';
import { appStore, ACHIEVEMENTS, computeXP } from '@/lib/appStore';

interface UnitGroup {
  unitNum: number;
  unitSlug: string;
  unitTitle: string;
  unitSummary: string;
  lessons: Lesson[];
}

export default function LearnIndex({ units }: { units: UnitGroup[] }) {
  const state = useAppState();
  const doneSet = new Set(state.progress.exercises);
  const totalLessons = units.reduce((n, u) => n + u.lessons.length, 0);
  const completedTotal = units.reduce((n, u) => n + u.lessons.filter((l) => doneSet.has(l.exercise.id)).length, 0);
  const pct = totalLessons ? Math.round((completedTotal / totalLessons) * 100) : 0;
  const xp = computeXP(state.progress);

  const firstPending = units.flatMap((u) => u.lessons).find((l) => !doneSet.has(l.exercise.id)) || units[0]?.lessons[0];

  const r = 28;
  const c = 2 * Math.PI * r;

  return (
    <div className="mx-auto max-w-[1240px] px-4 sm:px-6 py-12 grid gap-10 lg:grid-cols-[minmax(0,1fr)_300px] items-start">
      <div>
        <div className="flex items-center justify-between gap-6 mb-8">
          <div>
            <h1 className="text-4xl font-bold tracking-tight m-0">Learn HolyPHP</h1>
            <p className="text-base mt-3 mb-0 max-w-2xl" style={{ color: 'var(--secondary)' }}>
              Learn programming and HolyPHP from the ground up — step by step, with clear explanations, syntax-highlighted examples, interactive exercises, and 6 hands-on mini-apps.
            </p>
          </div>
          <img
            src="/images/hphp-mascot.png"
            alt="HolyPHP Elephpant"
            className="hphp-mark hidden sm:block w-24 h-auto object-contain shrink-0"
          />
        </div>

        {firstPending && (
          <a
            href={`/learn/${firstPending.unitSlug}/${firstPending.slug}/`}
            className="inline-flex items-center gap-2 px-4 py-2.5 rounded-[var(--radius-sm)] text-sm font-semibold no-underline mb-10"
            style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
          >
            {completedTotal > 0 ? `Continue: ${firstPending.title}` : `Start: ${firstPending.title}`}
            <ArrowRight size={15} />
          </a>
        )}

        <div className="space-y-4">
          {units.map((u, ui) => {
            const done = u.lessons.filter((l) => doneSet.has(l.exercise.id)).length;
            const total = u.lessons.length;
            const uPct = total ? done / total : 0;
            const allDone = done === total && total > 0;
            const ringR = 16;
            const ringC = 2 * Math.PI * ringR;
            const nextInUnit = u.lessons.find((l) => !doneSet.has(l.exercise.id)) || u.lessons[0];

            return (
              <div key={u.unitSlug} className="relative">
                {ui < units.length - 1 && (
                  <div
                    className="hidden sm:block absolute left-8 top-full w-px h-4"
                    style={{ background: allDone ? 'var(--accent)' : 'var(--border)' }}
                  />
                )}
                <div
                  className="rounded-[var(--radius-lg)] border p-5 transition-colors"
                  style={{
                    background: 'var(--surface)',
                    borderColor: allDone ? 'color-mix(in srgb, var(--accent) 45%, var(--border))' : 'var(--border)',
                  }}
                >
                  <div className="flex flex-col sm:flex-row sm:items-center sm:justify-between gap-4">
                    <div className="flex items-center gap-4 min-w-0">
                      <div className="relative w-10 h-10 shrink-0 flex items-center justify-center">
                        <svg width="40" height="40" viewBox="0 0 40 40" className="-rotate-90">
                          <circle cx="20" cy="20" r={ringR} fill="none" stroke="var(--border)" strokeWidth="3" />
                          <circle
                            cx="20" cy="20" r={ringR} fill="none"
                            stroke="var(--accent)" strokeWidth="3" strokeLinecap="round"
                            strokeDasharray={ringC}
                            strokeDashoffset={ringC * (1 - uPct)}
                          />
                        </svg>
                        <span className="absolute font-code text-[10px] font-semibold" style={{ color: allDone ? 'var(--accent)' : 'var(--secondary)' }}>
                          {allDone ? <Check size={13} /> : String(u.unitNum).padStart(2, '0')}
                        </span>
                      </div>
                      <div className="min-w-0">
                        <div className="flex items-center gap-2.5 flex-wrap">
                          <h2 className="text-base font-semibold m-0">{u.unitTitle}</h2>
                          <span className="font-code text-[11px] tabular-nums" style={{ color: 'var(--muted)' }}>
                            {done}/{total}
                          </span>
                        </div>
                        <p className="text-xs mt-0.5 mb-0" style={{ color: 'var(--muted)' }}>{u.unitSummary}</p>
                      </div>
                    </div>
                    <a
                      href={`/learn/${u.unitSlug}/${nextInUnit.slug}/`}
                      className="inline-flex items-center gap-1.5 text-xs font-medium no-underline px-3 py-1.5 rounded-[var(--radius-sm)] border"
                      style={{ borderColor: 'var(--border)', color: 'var(--accent)', background: 'var(--raised)' }}
                    >
                      {done === 0 ? 'Start' : allDone ? 'Review' : 'Continue'} <ArrowRight size={12} />
                    </a>
                  </div>

                  <div className="mt-4 pt-4 border-t grid sm:grid-cols-2 gap-2" style={{ borderColor: 'var(--border)' }}>
                    {u.lessons.map((l) => {
                      const ld = doneSet.has(l.exercise.id);
                      return (
                        <a
                          key={l.slug}
                          href={`/learn/${u.unitSlug}/${l.slug}/`}
                          className="flex items-center justify-between gap-2 px-3 py-2 rounded-[var(--radius-sm)] text-xs no-underline border transition-colors hover:border-[var(--border-high)]"
                          style={{ background: ld ? 'var(--accent-soft)' : 'var(--bg)', borderColor: ld ? 'color-mix(in srgb, var(--accent) 35%, var(--border))' : 'var(--border)', color: 'var(--text)' }}
                        >
                          <span className="flex items-center gap-2 min-w-0 truncate">
                            <span className="font-code text-[10px]" style={{ color: ld ? 'var(--accent)' : 'var(--muted)' }}>
                              {ld ? '✓' : `${String(u.unitNum).padStart(2, '0')}.${String(l.lessonNum).padStart(2, '0')}`}
                            </span>
                            <span className="truncate">{l.title}</span>
                            {l.isMiniApp && (
                              <span
                                className="shrink-0 px-1.5 py-0.5 rounded text-[9px] font-code uppercase tracking-wide"
                                style={{ background: 'color-mix(in srgb, var(--cyan) 14%, transparent)', color: 'var(--cyan)' }}
                              >
                                Mini-App
                              </span>
                            )}
                          </span>
                          <span className="text-[10px] shrink-0" style={{ color: 'var(--muted)' }}>{l.duration}</span>
                        </a>
                      );
                    })}
                  </div>
                </div>
              </div>
            );
          })}
        </div>
      </div>

      {/* Persistent Right Rail */}
      <aside className="lg:sticky lg:top-24 rounded-[var(--radius-lg)] border p-5" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
        <div className="text-[11px] font-semibold uppercase tracking-wider mb-4" style={{ color: 'var(--muted)' }}>
          Your progress
        </div>
        <div className="flex items-center gap-4 mb-5">
          <div className="relative w-16 h-16 shrink-0 flex items-center justify-center">
            <svg width="64" height="64" viewBox="0 0 64 64" className="-rotate-90">
              <circle cx="32" cy="32" r={r} fill="none" stroke="var(--border)" strokeWidth="4.5" />
              <circle
                cx="32" cy="32" r={r} fill="none" stroke="var(--accent)" strokeWidth="4.5" strokeLinecap="round"
                strokeDasharray={c} strokeDashoffset={c * (1 - pct / 100)}
              />
            </svg>
            <span className="absolute font-code text-xs font-bold tabular-nums">{pct}%</span>
          </div>
          <div>
            <div className="font-code text-xl font-bold tabular-nums" style={{ color: 'var(--accent)' }}>{xp} XP</div>
            <div className="text-xs" style={{ color: 'var(--muted)' }}>{completedTotal} of {totalLessons} lessons</div>
          </div>
        </div>

        <div className="border-t pt-4 mb-4" style={{ borderColor: 'var(--border)' }}>
          <div className="flex items-center justify-between text-xs mb-2.5">
            <span className="font-medium flex items-center gap-1.5"><Trophy size={13} style={{ color: 'var(--accent)' }} /> Achievements</span>
            <span className="font-code" style={{ color: 'var(--muted)' }}>{Object.keys(state.progress.achievements).length}/12</span>
          </div>
          <div className="space-y-2">
            {ACHIEVEMENTS.slice(0, 4).map((a) => {
              const ok = Boolean(state.progress.achievements[a.id]);
              return (
                <div key={a.id} className="flex items-center gap-2 text-xs">
                  <Sparkles size={12} style={{ color: ok ? 'var(--accent)' : 'var(--muted)' }} />
                  <span style={{ color: ok ? 'var(--text)' : 'var(--muted)' }}>{a.title}</span>
                </div>
              );
            })}
          </div>
          <button
            type="button"
            onClick={() => appStore.setDrawerOpen(true)}
            className="mt-4 w-full py-2 rounded-[var(--radius-sm)] border text-xs font-medium cursor-pointer"
            style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
          >
            View all 12 →
          </button>
        </div>

        {!state.user && (
          <p className="text-[11px] leading-relaxed m-0" style={{ color: 'var(--muted)' }}>
            Progress saves locally.{' '}
            <button
              type="button"
              onClick={() => appStore.openAuth('login')}
              className="underline cursor-pointer"
              style={{ color: 'var(--cyan)' }}
            >
              Log in
            </button>{' '}
            to sync across devices and run exercises online.
          </p>
        )}
      </aside>
    </div>
  );
}
