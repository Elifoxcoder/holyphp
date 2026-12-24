import React, { useEffect, useMemo, useRef, useState } from 'react';
import { Search } from 'lucide-react';

interface BuiltinRow {
  name: string;
  sig: string;
  desc: string;
  returnType?: string;
  isConstant?: boolean;
  category: string;
  unsafe: boolean;
}

export default function BuiltinsCatalog({ builtins }: { builtins: BuiltinRow[] }) {
  const [query, setQuery] = useState('');
  const [cat, setCat] = useState('All');
  const [onlySafe, setOnlySafe] = useState<'all' | 'safe' | 'unsafe'>('all');
  const inputRef = useRef<HTMLInputElement>(null);

  const categories = useMemo(() => {
    const counts = new Map<string, number>();
    for (const b of builtins) counts.set(b.category, (counts.get(b.category) || 0) + 1);
    return [...counts.entries()].sort((a, b) => a[0].localeCompare(b[0]));
  }, [builtins]);

  // Read initial ?category= and ?q= from URL so sidebar links deep-link cleanly
  useEffect(() => {
    if (typeof window === 'undefined') return;
    const params = new URLSearchParams(window.location.search);
    const urlCat = params.get('category');
    const urlQ = params.get('q');
    if (urlCat && categories.some(([c]) => c === urlCat)) {
      setCat(urlCat);
    }
    if (urlQ) {
      setQuery(urlQ);
    }
  }, [categories]);

  function selectCategory(nextCat: string) {
    setCat(nextCat);
    if (typeof window === 'undefined') return;
    const url = new URL(window.location.href);
    if (nextCat === 'All') url.searchParams.delete('category');
    else url.searchParams.set('category', nextCat);
    window.history.replaceState({}, '', url.toString());
  }

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === '/' && !e.metaKey && !e.ctrlKey && document.activeElement?.tagName !== 'INPUT' && document.activeElement?.tagName !== 'TEXTAREA') {
        e.preventDefault();
        e.stopPropagation();
        inputRef.current?.focus();
      }
    };
    window.addEventListener('keydown', onKey, true);
    return () => window.removeEventListener('keydown', onKey, true);
  }, []);

  const filtered = useMemo(() => {
    const q = query.trim().toLowerCase();
    return builtins.filter((b) => {
      if (cat !== 'All' && b.category !== cat) return false;
      if (onlySafe === 'safe' && b.unsafe) return false;
      if (onlySafe === 'unsafe' && !b.unsafe) return false;
      if (!q) return true;
      return b.name.toLowerCase().includes(q) || b.sig.toLowerCase().includes(q) || b.desc.toLowerCase().includes(q);
    });
  }, [builtins, query, cat, onlySafe]);

  return (
    <div className="mx-auto max-w-[1440px] px-4 sm:px-6 py-8 grid lg:grid-cols-[240px_minmax(0,1fr)] gap-8 items-start">
      <aside className="lg:sticky lg:top-20 rounded-[var(--radius-md)] border p-3" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
        <a href="/reference/" className="block text-xs px-2.5 py-1.5 mb-2 no-underline" style={{ color: 'var(--cyan)' }}>
          ← Language manual
        </a>
        <div className="px-2.5 text-[10px] font-semibold uppercase tracking-wider mb-1.5" style={{ color: 'var(--muted)' }}>
          Categories
        </div>
        <button
          type="button"
          onClick={() => selectCategory('All')}
          className="flex w-full items-center justify-between px-2.5 py-1.5 rounded text-xs cursor-pointer"
          style={{ background: cat === 'All' ? 'var(--accent-soft)' : 'transparent', color: cat === 'All' ? 'var(--accent)' : 'var(--secondary)' }}
        >
          <span>All</span>
          <span className="font-code text-[10px] tabular-nums">{builtins.length}</span>
        </button>
        {categories.map(([name, count]) => (
          <button
            key={name}
            type="button"
            onClick={() => selectCategory(name)}
            className="flex w-full items-center justify-between px-2.5 py-1.5 rounded text-xs cursor-pointer"
            style={{ background: cat === name ? 'var(--accent-soft)' : 'transparent', color: cat === name ? 'var(--accent)' : 'var(--secondary)' }}
          >
            <span className="truncate">{name}</span>
            <span className="font-code text-[10px] tabular-nums">{count}</span>
          </button>
        ))}
      </aside>

      <div className="min-w-0">
        <div className="flex flex-wrap items-end justify-between gap-4 mb-5">
          <div>
            <h1 className="text-3xl font-bold m-0">Built-in functions</h1>
            <p className="text-sm mt-1 mb-0" style={{ color: 'var(--secondary)' }}>
              {cat === 'All' ? 'Full runtime reference with parameters, return values, notes, and runnable examples.' : `Showing category: ${cat}`}
            </p>
          </div>
          <span className="font-code text-xs tabular-nums" style={{ color: 'var(--muted)' }}>
            {filtered.length} / {builtins.length}
          </span>
        </div>

        <div className="flex flex-wrap gap-3 mb-5">
          <div className="flex-1 min-w-[240px] flex items-center gap-2.5 px-3.5 h-10 rounded-[var(--radius-sm)] border" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <Search size={15} style={{ color: 'var(--muted)' }} />
            <input
              ref={inputRef}
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              placeholder="Filter by name, signature, or description… (press /)"
              className="flex-1 bg-transparent border-0 outline-none text-sm"
              style={{ color: 'var(--text)' }}
            />
          </div>
          <div className="inline-flex p-1 rounded-[var(--radius-sm)] border" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            {(['all', 'safe', 'unsafe'] as const).map((m) => (
              <button
                key={m}
                type="button"
                onClick={() => setOnlySafe(m)}
                className="px-3 py-1 rounded text-xs font-medium capitalize cursor-pointer"
                style={{
                  background: onlySafe === m ? 'var(--raised)' : 'transparent',
                  color: onlySafe === m ? 'var(--text)' : 'var(--muted)',
                }}
              >
                {m}
              </button>
            ))}
          </div>
        </div>

        <div className="rounded-[var(--radius-md)] border divide-y overflow-hidden" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          {filtered.length === 0 ? (
            <div className="p-8 text-center text-sm" style={{ color: 'var(--muted)' }}>
              No built-in functions match your filter.
            </div>
          ) : (
            filtered.map((b) => (
              <a
                key={b.name}
                href={`/reference/builtins/${b.name}/`}
                className="grid sm:grid-cols-[minmax(240px,46%)_1fr] gap-2 sm:gap-5 px-4 py-3 no-underline transition-colors hover:bg-[var(--hover)]"
                style={{ borderColor: 'var(--border)' }}
              >
                <div className="min-w-0">
                  <div className="font-code text-[13px] flex items-center gap-2 flex-wrap">
                    <span className="font-semibold" style={{ color: 'var(--syntax-function)' }}>
                      {b.name}{b.isConstant ? '' : '()'}
                    </span>
                    {b.returnType && (
                      <span className="text-[10px] px-1.5 py-0.5 rounded border" style={{ borderColor: 'var(--border)', color: 'var(--syntax-type)' }}>
                        {b.returnType}
                      </span>
                    )}
                    {b.isConstant && (
                      <span className="text-[10px] px-1.5 py-0.5 rounded border" style={{ borderColor: 'color-mix(in srgb, var(--accent) 40%, transparent)', color: 'var(--accent)' }}>
                        const
                      </span>
                    )}
                    {b.unsafe && (
                      <span className="text-[10px] px-1.5 py-0.5 rounded border" style={{ borderColor: 'color-mix(in srgb, var(--error) 45%, transparent)', color: 'var(--error)' }}>
                        unsafe
                      </span>
                    )}
                  </div>
                  <div className="font-code text-[11px] mt-0.5 truncate" style={{ color: 'var(--muted)' }}>
                    {b.sig}
                  </div>
                </div>
                <div className="text-xs leading-relaxed flex flex-col justify-center" style={{ color: 'var(--secondary)' }}>
                  <span>{b.desc}</span>
                </div>
              </a>
            ))
          )}
        </div>
      </div>
    </div>
  );
}
