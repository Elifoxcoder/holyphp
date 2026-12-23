import React, { useMemo, useState } from 'react';
import { Search } from 'lucide-react';

interface PkgSummary {
  name: string;
  version: string;
  description: string;
  source: 'core' | 'official' | 'community';
  category: string;
  symbolCount: number;
  symbolsText: string;
}

export default function PackagesCatalog({ packages }: { packages: PkgSummary[] }) {
  const [query, setQuery] = useState('');
  const [source, setSource] = useState<'all' | 'core' | 'official'>('all');
  const [sort, setSort] = useState<'name' | 'symbols'>('name');

  const filtered = useMemo(() => {
    const q = query.trim().toLowerCase();
    const list = packages.filter((p) => {
      if (source !== 'all' && p.source !== source) return false;
      if (!q) return true;
      return (
        p.name.toLowerCase().includes(q) ||
        p.description.toLowerCase().includes(q) ||
        p.category.toLowerCase().includes(q) ||
        p.symbolsText.includes(q)
      );
    });
    return sort === 'symbols'
      ? [...list].sort((a, b) => b.symbolCount - a.symbolCount || a.name.localeCompare(b.name))
      : [...list].sort((a, b) => a.name.localeCompare(b.name));
  }, [packages, query, source, sort]);

  const coreCount = packages.filter((p) => p.source === 'core').length;
  const offCount = packages.filter((p) => p.source === 'official').length;

  return (
    <div className="mx-auto max-w-[1240px] px-4 sm:px-6 py-10">
      <div className="flex flex-wrap items-end justify-between gap-4 mb-6">
        <div>
          <div className="text-xs font-code uppercase tracking-wider mb-1.5" style={{ color: 'var(--cyan)' }}>
            Package Registry
          </div>
          <h1 className="text-4xl font-bold m-0">Packages</h1>
          <p className="text-sm mt-2 mb-0" style={{ color: 'var(--secondary)' }}>
            Search across {packages.length} packages and their auto-extracted classes, methods, and functions.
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
            placeholder="Search packages, classes, functions, methods…"
            className="flex-1 bg-transparent border-0 outline-none text-sm"
            style={{ color: 'var(--text)' }}
          />
        </div>
        <select
          value={sort}
          onChange={(e) => setSort(e.target.value as 'name' | 'symbols')}
          className="h-10 px-3 rounded-[var(--radius-sm)] border text-xs cursor-pointer"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--text)' }}
        >
          <option value="name">Sort: Name</option>
          <option value="symbols">Sort: API symbols</option>
        </select>
      </div>

      <div className="flex flex-wrap gap-2 mb-6">
        {([
          ['all', `All (${packages.length})`],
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

      <div className="rounded-[var(--radius-lg)] border overflow-hidden" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
        <div className="overflow-x-auto">
          <table className="w-full text-sm border-collapse">
            <thead>
              <tr className="text-[11px] uppercase tracking-wider border-b" style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--muted)' }}>
                <th className="text-left px-4 py-3 font-medium">Package</th>
                <th className="text-left px-4 py-3 font-medium">Origin</th>
                <th className="text-left px-4 py-3 font-medium">Description</th>
                <th className="text-right px-4 py-3 font-medium whitespace-nowrap">API</th>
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
                  <td className="px-4 py-3 text-xs max-w-md" style={{ color: 'var(--secondary)' }}>
                    {p.description}
                  </td>
                  <td className="px-4 py-3 text-right font-code text-xs whitespace-nowrap tabular-nums" style={{ color: 'var(--muted)' }}>
                    {p.symbolCount} symbols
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
