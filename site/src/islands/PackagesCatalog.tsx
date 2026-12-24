import React, { useEffect, useMemo, useState } from 'react';
import { Search } from 'lucide-react';

interface PkgSummary {
  name: string;
  version: string;
  description: string;
  source: 'core' | 'official' | 'community';
  category: string;
  symbolCount: number;
  classCount?: number;
  functionCount?: number;
  enumCount?: number;
  constantCount?: number;
  exampleCount?: number;
  symbolsText: string;
}

function formatBreakdown(p: PkgSummary): string {
  const parts: string[] = [];
  if (p.classCount) parts.push(`${p.classCount} cls`);
  if (p.functionCount) parts.push(`${p.functionCount} fn`);
  if (p.enumCount) parts.push(`${p.enumCount} enum`);
  if (p.constantCount) parts.push(`${p.constantCount} const`);
  if (p.exampleCount) parts.push(`${p.exampleCount} ex`);
  return parts.length ? parts.join(' · ') : `${p.symbolCount} symbols`;
}

export default function PackagesCatalog({ packages }: { packages: PkgSummary[] }) {
  const [query, setQuery] = useState('');
  const [source, setSource] = useState<'all' | 'core' | 'official'>('all');
  const [category, setCategory] = useState('All');
  const [sort, setSort] = useState<'name' | 'symbols' | 'examples'>('name');

  const categories = useMemo(() => {
    const counts = new Map<string, number>();
    for (const p of packages) counts.set(p.category, (counts.get(p.category) || 0) + 1);
    return [...counts.entries()].sort((a, b) => a[0].localeCompare(b[0]));
  }, [packages]);

  useEffect(() => {
    if (typeof window === 'undefined') return;
    const urlCat = new URLSearchParams(window.location.search).get('category');
    if (urlCat && categories.some(([c]) => c === urlCat)) {
      setCategory(urlCat);
    }
  }, [categories]);

  function selectCategory(next: string) {
    setCategory(next);
    if (typeof window === 'undefined') return;
    const url = new URL(window.location.href);
    if (next === 'All') url.searchParams.delete('category');
    else url.searchParams.set('category', next);
    window.history.replaceState({}, '', url.toString());
  }

  const filtered = useMemo(() => {
    const q = query.trim().toLowerCase();
    const list = packages.filter((p) => {
      if (source !== 'all' && p.source !== source) return false;
      if (category !== 'All' && p.category !== category) return false;
      if (!q) return true;
      return (
        p.name.toLowerCase().includes(q) ||
        p.description.toLowerCase().includes(q) ||
        p.category.toLowerCase().includes(q) ||
        p.symbolsText.includes(q)
      );
    });
    if (sort === 'symbols') return [...list].sort((a, b) => b.symbolCount - a.symbolCount || a.name.localeCompare(b.name));
    if (sort === 'examples') return [...list].sort((a, b) => (b.exampleCount || 0) - (a.exampleCount || 0) || a.name.localeCompare(b.name));
    return [...list].sort((a, b) => a.name.localeCompare(b.name));
  }, [packages, query, source, category, sort]);

  const coreCount = packages.filter((p) => p.source === 'core').length;
  const offCount = packages.filter((p) => p.source === 'official').length;

  return (
    <div className="mx-auto max-w-[1280px] px-4 sm:px-6 py-10">
      <div className="flex flex-wrap items-end justify-between gap-4 mb-6">
        <div>
          <h1 className="text-4xl font-bold m-0">Packages &amp; Libraries</h1>
          <p className="text-sm mt-2 mb-0" style={{ color: 'var(--secondary)' }}>
            Explore {packages.length} libraries with extracted classes, properties, methods, enums, constants, and runnable examples.
          </p>
        </div>
        <span className="font-code text-xs tabular-nums" style={{ color: 'var(--muted)' }}>
          {filtered.length} shown
        </span>
      </div>

      <div className="flex flex-wrap gap-3 mb-4">
        <div className="flex-1 min-w-[260px] flex items-center gap-2.5 px-3.5 h-10 rounded-[var(--radius-sm)] border" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          <Search size={15} style={{ color: 'var(--muted)' }} />
          <input
            value={query}
            onChange={(e) => setQuery(e.target.value)}
            placeholder="Search packages, classes, functions, methods, properties…"
            className="flex-1 bg-transparent border-0 outline-none text-sm"
            style={{ color: 'var(--text)' }}
          />
        </div>
        <select
          value={sort}
          onChange={(e) => setSort(e.target.value as 'name' | 'symbols' | 'examples')}
          className="h-10 px-3 rounded-[var(--radius-sm)] border text-xs cursor-pointer"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--text)' }}
        >
          <option value="name">Sort: Name</option>
          <option value="symbols">Sort: API symbols</option>
          <option value="examples">Sort: Most examples</option>
        </select>
      </div>

      <div className="flex flex-wrap items-center gap-2 mb-3">
        {([
          ['all', `All origins (${packages.length})`],
          ['core', `Core (${coreCount})`],
          ['official', `Official (${offCount})`],
        ] as const).map(([k, lbl]) => (
          <button
            key={k}
            type="button"
            onClick={() => setSource(k)}
            className="px-3 py-1.5 rounded-full border text-xs font-medium cursor-pointer"
            style={{
              background: source === k ? 'var(--accent-soft)' : 'var(--surface)',
              borderColor: source === k ? 'color-mix(in srgb, var(--accent) 45%, var(--border))' : 'var(--border)',
              color: source === k ? 'var(--accent)' : 'var(--secondary)',
            }}
          >
            {lbl}
          </button>
        ))}
      </div>

      <div className="flex flex-wrap gap-1.5 mb-6">
        <button
          type="button"
          onClick={() => selectCategory('All')}
          className="px-2.5 py-1 rounded border text-[11px] cursor-pointer"
          style={{
            background: category === 'All' ? 'var(--raised)' : 'transparent',
            borderColor: category === 'All' ? 'var(--border-high)' : 'var(--border)',
            color: category === 'All' ? 'var(--text)' : 'var(--muted)',
          }}
        >
          All categories
        </button>
        {categories.map(([c, count]) => (
          <button
            key={c}
            type="button"
            onClick={() => selectCategory(c)}
            className="px-2.5 py-1 rounded border text-[11px] cursor-pointer"
            style={{
              background: category === c ? 'var(--raised)' : 'transparent',
              borderColor: category === c ? 'var(--cyan)' : 'var(--border)',
              color: category === c ? 'var(--cyan)' : 'var(--muted)',
            }}
          >
            {c} <span className="opacity-70">{count}</span>
          </button>
        ))}
      </div>

      <div className="rounded-[var(--radius-lg)] border overflow-hidden" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
        <div className="overflow-x-auto">
          <table className="w-full text-sm border-collapse">
            <thead>
              <tr className="text-[11px] uppercase tracking-wider border-b" style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--muted)' }}>
                <th className="text-left px-4 py-3 font-medium">Package</th>
                <th className="text-left px-4 py-3 font-medium">Origin</th>
                <th className="text-left px-4 py-3 font-medium">Category</th>
                <th className="text-left px-4 py-3 font-medium">Description</th>
                <th className="text-right px-4 py-3 font-medium whitespace-nowrap">API &amp; Examples</th>
                <th className="text-right px-4 py-3 font-medium">Version</th>
              </tr>
            </thead>
            <tbody>
              {filtered.map((p) => (
                <tr key={p.name} className="border-b last:border-b-0 hover:bg-[var(--hover)] transition-colors" style={{ borderColor: 'var(--border)' }}>
                  <td className="px-4 py-3 whitespace-nowrap">
                    <a href={`/packages/${p.name}/`} className="font-code font-semibold no-underline" style={{ color: 'var(--cyan)' }}>
                      {p.name}
                    </a>
                  </td>
                  <td className="px-4 py-3 whitespace-nowrap">
                    <span
                      className="text-[10px] font-medium px-2 py-0.5 rounded-full border capitalize"
                      style={{
                        background: p.source === 'core' ? 'var(--accent-soft)' : 'var(--raised)',
                        borderColor: p.source === 'core' ? 'color-mix(in srgb, var(--accent) 40%, var(--border))' : 'var(--border)',
                        color: p.source === 'core' ? 'var(--accent)' : 'var(--secondary)',
                      }}
                    >
                      {p.source}
                    </span>
                  </td>
                  <td className="px-4 py-3 text-xs whitespace-nowrap" style={{ color: 'var(--muted)' }}>
                    {p.category}
                  </td>
                  <td className="px-4 py-3 text-xs max-w-md" style={{ color: 'var(--secondary)' }}>
                    {p.description}
                  </td>
                  <td className="px-4 py-3 text-right font-code text-[11px] whitespace-nowrap tabular-nums" style={{ color: 'var(--muted)' }}>
                    {formatBreakdown(p)}
                  </td>
                  <td className="px-4 py-3 text-right font-code text-xs whitespace-nowrap tabular-nums" style={{ color: 'var(--muted)' }}>
                    {p.version}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </div>
    </div>
  );
}
