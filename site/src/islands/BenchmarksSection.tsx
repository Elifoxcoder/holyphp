import React, { useState } from 'react';
import { ChevronDown, ExternalLink } from 'lucide-react';
import benchmarksData from '@/generated/benchmarks.json';

export default function BenchmarksSection() {
  const [view, setView] = useState<'challenge' | 'sqlite'>('challenge');
  const [openMeth, setOpenMeth] = useState(false);

  const ch = benchmarksData.challenge;
  const sq = benchmarksData.sqlite;
  const maxVus = Math.max(...ch.rows.map((r) => r.vus || 0), 1);

  return (
    <section id="benchmarks" className="mx-auto max-w-[1240px] px-4 sm:px-6 py-20">
      <div className="flex flex-wrap items-end justify-between gap-4 mb-6">
        <div>
          <div className="text-xs font-code uppercase tracking-wider mb-2" style={{ color: 'var(--cyan)' }}>
            Benchmarks
          </div>
          <h2 className="text-[28px] font-semibold tracking-tight m-0">Measured performance</h2>
          <p className="text-sm mt-2 mb-0 max-w-xl" style={{ color: 'var(--secondary)' }}>
            Verified measurements from reproducible suites. Cells without a comparable official run are marked with an em dash.
          </p>
        </div>
        <div
          className="inline-flex p-1 rounded-[var(--radius-sm)] border"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
        >
          <button
            type="button"
            onClick={() => setView('challenge')}
            className="px-3 py-1.5 rounded text-xs font-medium cursor-pointer transition-colors"
            style={{
              background: view === 'challenge' ? 'var(--raised)' : 'transparent',
              color: view === 'challenge' ? 'var(--text)' : 'var(--muted)',
            }}
          >
            $12 Server
          </button>
          <button
            type="button"
            onClick={() => setView('sqlite')}
            className="px-3 py-1.5 rounded text-xs font-medium cursor-pointer transition-colors"
            style={{
              background: view === 'sqlite' ? 'var(--raised)' : 'transparent',
              color: view === 'sqlite' ? 'var(--text)' : 'var(--muted)',
            }}
          >
            SQLite
          </button>
        </div>
      </div>

      <div
        className="rounded-[var(--radius-lg)] border overflow-hidden"
        style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
      >
        <div className="px-5 py-3 border-b flex flex-wrap items-center justify-between gap-2 text-xs" style={{ borderColor: 'var(--border)', color: 'var(--muted)' }}>
          <span>{view === 'challenge' ? ch.subtitle : sq.subtitle}</span>
          <a
            href={view === 'challenge' ? ch.sourceUrl : sq.sourceUrl}
            target="_blank"
            rel="noopener"
            className="inline-flex items-center gap-1 no-underline hover:underline"
            style={{ color: 'var(--cyan)' }}
          >
            Source data <ExternalLink size={11} />
          </a>
        </div>

        <div className="overflow-x-auto">
          {view === 'challenge' ? (
            <table className="w-full text-sm border-collapse tabular-nums">
              <thead>
                <tr className="text-[11px] uppercase tracking-wider border-b" style={{ borderColor: 'var(--border)', color: 'var(--muted)', background: 'var(--raised)' }}>
                  <th className="text-left px-5 py-3 font-medium">Language</th>
                  <th className="text-right px-5 py-3 font-medium">Sustained VUs ↑</th>
                  <th className="text-left px-5 py-3 font-medium hidden sm:table-cell w-64">Relative</th>
                  <th className="text-right px-5 py-3 font-medium">CPU / req ↓</th>
                  <th className="text-left px-5 py-3 font-medium">Notes</th>
                </tr>
              </thead>
              <tbody>
                {ch.rows.map((r) => (
                  <tr
                    key={r.lang}
                    className="border-b last:border-b-0"
                    style={{
                      borderColor: 'var(--border)',
                      background: r.highlight ? 'var(--accent-soft)' : 'transparent',
                    }}
                  >
                    <td className="px-5 py-3 font-medium whitespace-nowrap" style={{ color: r.highlight ? 'var(--accent)' : 'var(--text)' }}>
                      {r.lang}
                    </td>
                    <td className="px-5 py-3 text-right font-code whitespace-nowrap" style={{ color: r.vus ? 'var(--text)' : 'var(--muted)' }}>
                      {r.vus ? r.vus.toLocaleString('en-US') : '—'}
                    </td>
                    <td className="px-5 py-3 hidden sm:table-cell">
                      {r.vus ? (
                        <div className="h-1.5 rounded-full overflow-hidden" style={{ background: 'var(--raised)' }}>
                          <div
                            className="h-full rounded-full"
                            style={{
                              width: `${Math.round((r.vus / maxVus) * 100)}%`,
                              background: r.highlight ? 'var(--accent)' : 'var(--border-high)',
                            }}
                          />
                        </div>
                      ) : (
                        <span className="text-xs" style={{ color: 'var(--muted)' }}>—</span>
                      )}
                    </td>
                    <td className="px-5 py-3 text-right font-code whitespace-nowrap" style={{ color: r.cpuPerReq ? 'var(--text)' : 'var(--muted)' }}>
                      {r.cpuPerReq ? `${r.cpuPerReq} µs` : '—'}
                    </td>
                    <td className="px-5 py-3 text-xs" style={{ color: 'var(--secondary)' }}>{r.note}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          ) : (
            <table className="w-full text-sm border-collapse tabular-nums">
              <thead>
                <tr className="text-[11px] uppercase tracking-wider border-b" style={{ borderColor: 'var(--border)', color: 'var(--muted)', background: 'var(--raised)' }}>
                  <th className="text-left px-5 py-3 font-medium">Workload</th>
                  <th className="text-right px-5 py-3 font-medium">Baseline (-O2)</th>
                  <th className="text-right px-5 py-3 font-medium">Final (-O3) ↓</th>
                  <th className="text-right px-5 py-3 font-medium">malloc / op</th>
                  <th className="text-right px-5 py-3 font-medium">Bytes / op</th>
                </tr>
              </thead>
              <tbody>
                {sq.rows.map((r) => (
                  <tr key={r.workload} className="border-b last:border-b-0" style={{ borderColor: 'var(--border)' }}>
                    <td className="px-5 py-3 font-medium">{r.workload}</td>
                    <td className="px-5 py-3 text-right font-code" style={{ color: 'var(--muted)' }}>{r.baselineNs.toLocaleString('en-US')} ns</td>
                    <td className="px-5 py-3 text-right font-code font-semibold" style={{ color: 'var(--accent)' }}>{r.finalNs.toLocaleString('en-US')} ns</td>
                    <td className="px-5 py-3 text-right font-code" style={{ color: 'var(--secondary)' }}>{r.mallocs}</td>
                    <td className="px-5 py-3 text-right font-code" style={{ color: 'var(--secondary)' }}>{r.bytes}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          )}
        </div>

        <button
          type="button"
          onClick={() => setOpenMeth((v) => !v)}
          className="w-full flex items-center justify-between px-5 py-3 border-t text-xs font-medium cursor-pointer"
          style={{ borderColor: 'var(--border)', color: 'var(--secondary)', background: 'var(--raised)' }}
        >
          <span>Methodology, hardware, and reproducibility</span>
          <ChevronDown size={14} style={{ transform: openMeth ? 'rotate(180deg)' : undefined, transition: 'transform 150ms' }} />
        </button>
        {openMeth && (
          <div className="px-5 py-4 text-xs leading-relaxed border-t" style={{ borderColor: 'var(--border)', color: 'var(--secondary)' }}>
            {view === 'challenge' ? ch.methodology : sq.methodology}
          </div>
        )}
      </div>
    </section>
  );
}
