import React, { useMemo, useState } from 'react';
import { Copy, Check, ExternalLink, Search, ArrowUpRight, ChevronDown } from 'lucide-react';
import HphpCodeBlock from '@/editor/HphpCodeBlock';
import { bridge } from '@/lib/bridge';

interface ParamMeta {
  name: string;
  type: string;
  optional: boolean;
  defaultVal: string;
  byRef: boolean;
  variadic: boolean;
}

interface MethodMeta {
  name: string;
  sig: string;
  vis: string;
  static: boolean;
  params: ParamMeta[];
  returnType: string;
  doc: string;
  throws?: string[];
  internal?: boolean;
  line: number;
}

interface PropMeta {
  name: string;
  type: string;
  vis: string;
  static: boolean;
  defaultVal: string;
  doc: string;
  line: number;
}

interface PkgDetailProps {
  pkg: any;
}

function ParamTable({ params }: { params: ParamMeta[] }) {
  if (!params || params.length === 0) return null;
  return (
    <div className="mt-2.5 rounded-[var(--radius-sm)] border overflow-x-auto" style={{ borderColor: 'var(--border)', background: 'var(--editor)' }}>
      <table className="w-full text-[11px] border-collapse">
        <thead>
          <tr className="border-b uppercase tracking-wider text-[10px]" style={{ borderColor: 'var(--border)', background: 'var(--raised)', color: 'var(--muted)' }}>
            <th className="text-left px-3 py-1.5 font-medium">Param</th>
            <th className="text-left px-3 py-1.5 font-medium">Type</th>
            <th className="text-left px-3 py-1.5 font-medium">Default</th>
            <th className="text-left px-3 py-1.5 font-medium">Flags</th>
          </tr>
        </thead>
        <tbody>
          {params.map((p, idx) => (
            <tr key={`${p.name}-${idx}`} className="border-b last:border-b-0" style={{ borderColor: 'var(--border)' }}>
              <td className="px-3 py-1.5 font-code whitespace-nowrap" style={{ color: 'var(--syntax-var)' }}>
                {p.byRef ? '&' : ''}{p.variadic ? '...' : ''}{p.name}
              </td>
              <td className="px-3 py-1.5 font-code whitespace-nowrap" style={{ color: 'var(--syntax-type)' }}>
                {p.type || 'mixed'}
              </td>
              <td className="px-3 py-1.5 font-code whitespace-nowrap" style={{ color: 'var(--muted)' }}>
                {p.defaultVal || '—'}
              </td>
              <td className="px-3 py-1.5 whitespace-nowrap">
                <div className="flex gap-1">
                  <span
                    className="text-[9px] px-1.5 py-0.5 rounded border"
                    style={p.optional
                      ? { borderColor: 'var(--border)', color: 'var(--muted)' }
                      : { borderColor: 'color-mix(in srgb, var(--accent) 35%, transparent)', color: 'var(--accent)' }}
                  >
                    {p.optional ? 'optional' : 'required'}
                  </span>
                  {p.byRef && (
                    <span className="text-[9px] px-1.5 py-0.5 rounded border" style={{ borderColor: 'color-mix(in srgb, var(--cyan) 40%, transparent)', color: 'var(--cyan)' }}>
                      by-ref
                    </span>
                  )}
                  {p.variadic && (
                    <span className="text-[9px] px-1.5 py-0.5 rounded border" style={{ borderColor: 'var(--border)', color: 'var(--muted)' }}>
                      variadic
                    </span>
                  )}
                </div>
              </td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

function ThrowsBadges({ throwsList }: { throwsList?: string[] }) {
  if (!throwsList || throwsList.length === 0) return null;
  return (
    <div className="mt-2 flex flex-wrap items-center gap-1.5">
      <span className="text-[10px] font-semibold uppercase tracking-wider" style={{ color: 'var(--error)' }}>
        Throws
      </span>
      {throwsList.map((t, idx) => (
        <span
          key={idx}
          className="font-code text-[10px] px-2 py-0.5 rounded border"
          style={{ borderColor: 'color-mix(in srgb, var(--error) 40%, transparent)', color: 'var(--error)', background: 'color-mix(in srgb, var(--error) 8%, transparent)' }}
        >
          {t}
        </span>
      ))}
    </div>
  );
}

function MethodCard({ m }: { m: MethodMeta }) {
  const isCtor = m.name === '__construct';
  return (
    <div className="p-3.5 rounded-[var(--radius-sm)] border" style={{ borderColor: 'var(--border)', background: 'var(--surface)' }}>
      <div className="flex flex-wrap items-center justify-between gap-2 mb-1">
        <div className="flex items-center gap-2 flex-wrap">
          <code className="text-xs font-semibold font-code" style={{ color: 'var(--syntax-function)' }}>
            {m.vis} {m.static ? 'static ' : ''}function {m.sig}
          </code>
          {isCtor && (
            <span className="text-[10px] px-1.5 py-0.5 rounded border" style={{ borderColor: 'color-mix(in srgb, var(--accent) 40%, transparent)', color: 'var(--accent)', background: 'var(--accent-soft)' }}>
              constructor
            </span>
          )}
          {m.returnType && m.returnType !== 'mixed' && (
            <span className="text-[10px] font-code px-1.5 py-0.5 rounded border" style={{ borderColor: 'var(--border)', color: 'var(--syntax-type)' }}>
              → {m.returnType}
            </span>
          )}
        </div>
        <span className="font-code text-[10px]" style={{ color: 'var(--muted)' }}>line {m.line}</span>
      </div>
      {m.doc && <p className="text-xs leading-relaxed m-0 mt-1.5" style={{ color: 'var(--secondary)' }}>{m.doc}</p>}
      <ParamTable params={m.params} />
      <ThrowsBadges throwsList={m.throws} />
    </div>
  );
}

export default function PackageDetail({ pkg }: PkgDetailProps) {
  const [tab, setTab] = useState<'overview' | 'api' | 'examples' | 'source'>('overview');
  const [copiedCmd, setCopiedCmd] = useState<string | null>(null);
  const [apiQuery, setApiQuery] = useState('');
  const [apiKind, setApiKind] = useState<'all' | 'classes' | 'interfaces' | 'functions' | 'enums' | 'constants'>('all');
  const [showInternal, setShowInternal] = useState(false);
  const [activeFileIdx, setActiveFileIdx] = useState(0);

  const files: Array<{ rel: string; lines: number; truncated: boolean; content: string }> = pkg.files || [];
  const activeFile = files[activeFileIdx] || files[0];
  const installCmd = pkg.source === 'core' ? `import "${pkg.name}";` : `hphp install ${pkg.name}`;
  const importLine = `import "${pkg.name}";`;

  const classes = pkg.api?.classes || [];
  const interfaces = pkg.api?.interfaces || [];
  const functions = pkg.api?.functions || [];
  const internalFunctions = pkg.api?.internalFunctions || [];
  const enums = pkg.api?.enums || [];
  const constants = pkg.api?.constants || [];

  function copyText(text: string, id: string) {
    navigator.clipboard?.writeText(text);
    setCopiedCmd(id);
    setTimeout(() => setCopiedCmd(null), 1500);
  }

  function jumpToSymbol(anchorId: string) {
    setTab('api');
    setApiKind('all');
    setApiQuery('');
    setTimeout(() => {
      document.getElementById(anchorId)?.scrollIntoView({ behavior: 'smooth', block: 'start' });
    }, 60);
  }

  const q = apiQuery.trim().toLowerCase();

  const filteredClasses = useMemo(() => {
    if (apiKind !== 'all' && apiKind !== 'classes') return [];
    if (!q) return classes;
    return classes
      .map((c: any) => {
        const clsHit = c.name.toLowerCase().includes(q) || (c.doc || '').toLowerCase().includes(q);
        const matchProps = (c.properties || []).filter((p: PropMeta) => p.name.toLowerCase().includes(q) || (p.doc || '').toLowerCase().includes(q));
        const matchMethods = (c.methods || []).filter((m: MethodMeta) => m.name.toLowerCase().includes(q) || m.sig.toLowerCase().includes(q) || (m.doc || '').toLowerCase().includes(q));
        if (clsHit) return c;
        if (matchProps.length || matchMethods.length) return { ...c, properties: matchProps, methods: matchMethods };
        return null;
      })
      .filter(Boolean);
  }, [classes, apiKind, q]);

  const filteredInterfaces = useMemo(() => {
    if (apiKind !== 'all' && apiKind !== 'interfaces') return [];
    if (!q) return interfaces;
    return interfaces.filter((ifc: any) =>
      ifc.name.toLowerCase().includes(q) ||
      (ifc.doc || '').toLowerCase().includes(q) ||
      (ifc.methods || []).some((m: MethodMeta) => m.name.toLowerCase().includes(q))
    );
  }, [interfaces, apiKind, q]);

  const filteredFunctions = useMemo(() => {
    if (apiKind !== 'all' && apiKind !== 'functions') return [];
    if (!q) return functions;
    return functions.filter((f: any) =>
      f.name.toLowerCase().includes(q) || f.sig.toLowerCase().includes(q) || (f.doc || '').toLowerCase().includes(q)
    );
  }, [functions, apiKind, q]);

  const filteredInternals = useMemo(() => {
    if (apiKind !== 'all' && apiKind !== 'functions') return [];
    if (!showInternal && !q) return [];
    if (!q) return internalFunctions;
    return internalFunctions.filter((f: any) =>
      f.name.toLowerCase().includes(q) || f.sig.toLowerCase().includes(q) || (f.doc || '').toLowerCase().includes(q)
    );
  }, [internalFunctions, apiKind, q, showInternal]);

  const filteredEnums = useMemo(() => {
    if (apiKind !== 'all' && apiKind !== 'enums') return [];
    if (!q) return enums;
    return enums.filter((e: any) =>
      e.name.toLowerCase().includes(q) ||
      (e.cases || []).some((c: any) => (typeof c === 'string' ? c : c.name).toLowerCase().includes(q))
    );
  }, [enums, apiKind, q]);

  const filteredConstants = useMemo(() => {
    if (apiKind !== 'all' && apiKind !== 'constants') return [];
    if (!q) return constants;
    return constants.filter((c: any) =>
      c.name.toLowerCase().includes(q) || (c.doc || '').toLowerCase().includes(q)
    );
  }, [constants, apiKind, q]);

  const hasApiMatches =
    filteredClasses.length > 0 ||
    filteredInterfaces.length > 0 ||
    filteredFunctions.length > 0 ||
    filteredInternals.length > 0 ||
    filteredEnums.length > 0 ||
    filteredConstants.length > 0;

  return (
    <div className="mx-auto max-w-[1200px] px-4 sm:px-6 py-10">
      <div className="text-xs font-code mb-3 flex flex-wrap items-center gap-1.5" style={{ color: 'var(--muted)' }}>
        <a href="/packages/" className="no-underline hover:underline" style={{ color: 'var(--cyan)' }}>Packages</a>
        <span>/</span>
        <a href={`/packages/?category=${encodeURIComponent(pkg.category)}`} className="no-underline hover:underline" style={{ color: 'var(--muted)' }}>
          {pkg.category}
        </a>
        <span>/</span>
        <span style={{ color: 'var(--text)' }}>{pkg.name}</span>
      </div>

      <div className="flex flex-wrap items-start justify-between gap-4 mb-5">
        <div className="min-w-0">
          <div className="flex items-center gap-2.5 flex-wrap">
            <h1 className="text-3xl font-bold font-code m-0">{pkg.name}</h1>
            <span
              className="text-xs font-medium px-2.5 py-0.5 rounded-full border capitalize"
              style={{
                background: pkg.source === 'core' ? 'var(--accent-soft)' : 'var(--raised)',
                borderColor: pkg.source === 'core' ? 'color-mix(in srgb, var(--accent) 40%, var(--border))' : 'var(--border)',
                color: pkg.source === 'core' ? 'var(--accent)' : 'var(--secondary)',
              }}
            >
              {pkg.source}
            </span>
            <span className="font-code text-xs px-2 py-0.5 rounded border" style={{ borderColor: 'var(--border)', color: 'var(--muted)' }}>
              v{pkg.version}
            </span>
            <span className="text-xs px-2 py-0.5 rounded border" style={{ borderColor: 'var(--border)', color: 'var(--cyan)' }}>
              {pkg.category}
            </span>
          </div>
          <p className="text-sm mt-2.5 mb-3 max-w-3xl leading-relaxed" style={{ color: 'var(--secondary)' }}>
            {pkg.description}
          </p>
          <div className="flex flex-wrap gap-2 text-[11px] font-code" style={{ color: 'var(--muted)' }}>
            {classes.length > 0 && <span>{classes.length} class{classes.length === 1 ? '' : 'es'}</span>}
            {interfaces.length > 0 && <span>· {interfaces.length} interface{interfaces.length === 1 ? '' : 's'}</span>}
            {functions.length > 0 && <span>· {functions.length} function{functions.length === 1 ? '' : 's'}</span>}
            {enums.length > 0 && <span>· {enums.length} enum{enums.length === 1 ? '' : 's'}</span>}
            {constants.length > 0 && <span>· {constants.length} const{constants.length === 1 ? '' : 's'}</span>}
            <span>· {pkg.examples?.length || 0} example{(pkg.examples?.length || 0) === 1 ? '' : 's'}</span>
          </div>
        </div>
        <a
          href={`https://github.com/Elifoxcoder/holyphp/tree/main/packages/lib/${pkg.name}`}
          target="_blank"
          rel="noopener"
          className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-[var(--radius-sm)] border text-xs no-underline shrink-0"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--secondary)' }}
        >
          Source on GitHub <ExternalLink size={12} />
        </a>
      </div>

      {/* Install / import command bar */}
      <div className="flex items-center justify-between gap-3 rounded-[var(--radius-md)] border px-4 py-2.5 font-code text-xs mb-6" style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}>
        <code style={{ color: 'var(--text)' }}>
          <span style={{ color: 'var(--muted)' }}>{pkg.source === 'core' ? '' : '$ '}</span>
          {installCmd}
        </code>
        <button
          type="button"
          onClick={() => copyText(installCmd, 'install')}
          className="inline-flex items-center gap-1 px-2.5 py-1 rounded border text-[11px] font-ui cursor-pointer"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--text)' }}
        >
          {copiedCmd === 'install' ? <Check size={12} style={{ color: 'var(--accent)' }} /> : <Copy size={12} />}
          {copiedCmd === 'install' ? 'Copied' : 'Copy'}
        </button>
      </div>

      {/* Tabs */}
      <div className="flex gap-1 border-b mb-6 overflow-x-auto" style={{ borderColor: 'var(--border)' }}>
        {([
          ['overview', 'Overview'],
          ['api', `API Reference (${pkg.symbolCount})`],
          ['examples', `Examples (${pkg.examples?.length || 0})`],
          ['source', `Source (${files.length} ${files.length === 1 ? 'file' : 'files'})`],
        ] as const).map(([k, lbl]) => (
          <button
            key={k}
            type="button"
            onClick={() => setTab(k)}
            className="relative px-4 py-2.5 text-sm font-medium whitespace-nowrap cursor-pointer"
            style={{ color: tab === k ? 'var(--accent)' : 'var(--secondary)' }}
          >
            {lbl}
            {tab === k && <span className="absolute bottom-[-1px] left-2 right-2 h-[2px]" style={{ background: 'var(--accent)' }} />}
          </button>
        ))}
      </div>

      {/* ---------------- OVERVIEW TAB ---------------- */}
      {tab === 'overview' && (
        <div className="grid lg:grid-cols-[minmax(0,1fr)_300px] gap-6 items-start">
          <div className="space-y-6 min-w-0">
            <section className="rounded-[var(--radius-md)] border p-5" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
              <h2 className="text-sm font-semibold uppercase tracking-wider m-0 mb-3" style={{ color: 'var(--muted)' }}>
                About this library
              </h2>
              <div className="space-y-3 text-sm leading-relaxed" style={{ color: 'var(--secondary)' }}>
                {(pkg.overviewParagraphs || [pkg.description]).map((p: string, idx: number) => (
                  <p key={idx} className="m-0">{p}</p>
                ))}
              </div>
            </section>

            {pkg.quickstart && (
              <section>
                <div className="flex items-center justify-between gap-2 mb-2">
                  <h2 className="text-sm font-semibold uppercase tracking-wider m-0" style={{ color: 'var(--muted)' }}>
                    Quickstart
                  </h2>
                  <button
                    type="button"
                    onClick={() => bridge.sendToPlayground({ code: pkg.quickstart, filename: `${pkg.name}_quickstart.hphp`, autoRun: true })}
                    className="inline-flex items-center gap-1 text-xs font-medium cursor-pointer hover:underline"
                    style={{ color: 'var(--cyan)' }}
                  >
                    Send to Playground <ArrowUpRight size={13} />
                  </button>
                </div>
                <HphpCodeBlock code={pkg.quickstart} caption={`${pkg.name}_quickstart.hphp`} showLineNumbers />
              </section>
            )}

            <section className="rounded-[var(--radius-md)] border p-5 space-y-4" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
              <div className="flex items-center justify-between">
                <h2 className="text-sm font-semibold uppercase tracking-wider m-0" style={{ color: 'var(--muted)' }}>
                  API at a glance
                </h2>
                <button
                  type="button"
                  onClick={() => setTab('api')}
                  className="text-xs font-medium cursor-pointer hover:underline"
                  style={{ color: 'var(--cyan)' }}
                >
                  Open full API reference →
                </button>
              </div>

              {classes.length > 0 && (
                <div>
                  <div className="text-[11px] font-medium mb-1.5" style={{ color: 'var(--muted)' }}>Classes ({classes.length})</div>
                  <div className="flex flex-wrap gap-1.5">
                    {classes.map((c: any) => (
                      <button
                        key={c.name}
                        type="button"
                        onClick={() => jumpToSymbol(`sym-class-${c.name}`)}
                        className="font-code text-xs px-2.5 py-1 rounded border cursor-pointer hover:border-[var(--border-high)]"
                        style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--syntax-type)' }}
                      >
                        {c.name}
                      </button>
                    ))}
                  </div>
                </div>
              )}

              {interfaces.length > 0 && (
                <div>
                  <div className="text-[11px] font-medium mb-1.5" style={{ color: 'var(--muted)' }}>Interfaces ({interfaces.length})</div>
                  <div className="flex flex-wrap gap-1.5">
                    {interfaces.map((ifc: any) => (
                      <button
                        key={ifc.name}
                        type="button"
                        onClick={() => jumpToSymbol(`sym-iface-${ifc.name}`)}
                        className="font-code text-xs px-2.5 py-1 rounded border cursor-pointer hover:border-[var(--border-high)]"
                        style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--cyan)' }}
                      >
                        {ifc.name}
                      </button>
                    ))}
                  </div>
                </div>
              )}

              {functions.length > 0 && (
                <div>
                  <div className="text-[11px] font-medium mb-1.5" style={{ color: 'var(--muted)' }}>Public functions ({functions.length})</div>
                  <div className="flex flex-wrap gap-1.5">
                    {functions.slice(0, 28).map((fn: any) => (
                      <button
                        key={fn.name}
                        type="button"
                        onClick={() => jumpToSymbol(`sym-fn-${fn.name}`)}
                        className="font-code text-xs px-2.5 py-1 rounded border cursor-pointer hover:border-[var(--border-high)]"
                        style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--syntax-function)' }}
                      >
                        {fn.name}()
                      </button>
                    ))}
                    {functions.length > 28 && (
                      <button
                        type="button"
                        onClick={() => setTab('api')}
                        className="text-xs px-2.5 py-1 rounded border cursor-pointer"
                        style={{ borderColor: 'var(--border)', color: 'var(--muted)' }}
                      >
                        +{functions.length - 28} more
                      </button>
                    )}
                  </div>
                </div>
              )}

              {enums.length > 0 && (
                <div>
                  <div className="text-[11px] font-medium mb-1.5" style={{ color: 'var(--muted)' }}>Enums ({enums.length})</div>
                  <div className="flex flex-wrap gap-1.5">
                    {enums.map((en: any) => (
                      <button
                        key={en.name}
                        type="button"
                        onClick={() => jumpToSymbol(`sym-enum-${en.name}`)}
                        className="font-code text-xs px-2.5 py-1 rounded border cursor-pointer hover:border-[var(--border-high)]"
                        style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--syntax-type)' }}
                      >
                        enum {en.name}
                      </button>
                    ))}
                  </div>
                </div>
              )}

              {constants.length > 0 && (
                <div>
                  <div className="text-[11px] font-medium mb-1.5" style={{ color: 'var(--muted)' }}>Constants ({constants.length})</div>
                  <div className="flex flex-wrap gap-1.5">
                    {constants.map((c: any) => (
                      <button
                        key={c.name}
                        type="button"
                        onClick={() => jumpToSymbol(`sym-const-${c.name}`)}
                        className="font-code text-xs px-2.5 py-1 rounded border cursor-pointer hover:border-[var(--border-high)]"
                        style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--syntax-number)' }}
                      >
                        {c.name}
                      </button>
                    ))}
                  </div>
                </div>
              )}
            </section>
          </div>

          <aside className="rounded-[var(--radius-md)] border p-4 text-xs space-y-3" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="text-[10px] font-semibold uppercase tracking-wider" style={{ color: 'var(--muted)' }}>Package details</div>
            <div className="flex justify-between gap-2"><span style={{ color: 'var(--muted)' }}>Version</span><span className="font-code">{pkg.version}</span></div>
            <div className="flex justify-between gap-2"><span style={{ color: 'var(--muted)' }}>Origin</span><span className="capitalize">{pkg.source}</span></div>
            <div className="flex justify-between gap-2"><span style={{ color: 'var(--muted)' }}>Category</span><span>{pkg.category}</span></div>
            <div className="flex justify-between gap-2"><span style={{ color: 'var(--muted)' }}>Author</span><span>{pkg.author}</span></div>
            <div className="flex justify-between gap-2"><span style={{ color: 'var(--muted)' }}>Entry file</span><span className="font-code">{pkg.entry}</span></div>
            <div className="flex justify-between gap-2"><span style={{ color: 'var(--muted)' }}>Files</span><span className="font-code">{files.length}</span></div>
            <div className="flex justify-between gap-2"><span style={{ color: 'var(--muted)' }}>Total lines</span><span className="font-code">{pkg.sourceLines}</span></div>
            <div className="flex justify-between gap-2"><span style={{ color: 'var(--muted)' }}>Public symbols</span><span className="font-code">{pkg.symbolCount}</span></div>

            {pkg.source === 'official' && (
              <div className="pt-2 border-t space-y-1.5" style={{ borderColor: 'var(--border)' }}>
                <div className="text-[10px] font-semibold uppercase tracking-wider" style={{ color: 'var(--muted)' }}>Usage after install</div>
                <div className="flex items-center justify-between gap-2 rounded px-2.5 py-1.5 font-code text-[11px]" style={{ background: 'var(--editor)' }}>
                  <span>{importLine}</span>
                  <button type="button" onClick={() => copyText(importLine, 'import')} className="cursor-pointer" style={{ color: 'var(--muted)' }}>
                    {copiedCmd === 'import' ? <Check size={12} style={{ color: 'var(--accent)' }} /> : <Copy size={12} />}
                  </button>
                </div>
              </div>
            )}

            {(pkg.imports?.length || 0) > 0 && (
              <div className="pt-2 border-t space-y-1.5" style={{ borderColor: 'var(--border)' }}>
                <div className="text-[10px] font-semibold uppercase tracking-wider" style={{ color: 'var(--muted)' }}>Imports / modules</div>
                <div className="flex flex-wrap gap-1">
                  {pkg.imports.map((im: string) => (
                    <span key={im} className="font-code text-[10px] px-1.5 py-0.5 rounded border" style={{ borderColor: 'var(--border)', color: 'var(--secondary)' }}>
                      {im}
                    </span>
                  ))}
                </div>
              </div>
            )}
          </aside>
        </div>
      )}

      {/* ---------------- API REFERENCE TAB ---------------- */}
      {tab === 'api' && (
        <div className="space-y-6">
          {/* Search & filter toolbar */}
          <div className="sticky top-16 z-20 rounded-[var(--radius-md)] border p-3 flex flex-wrap items-center gap-3" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="flex-1 min-w-[220px] flex items-center gap-2 px-3 h-9 rounded-[var(--radius-sm)] border" style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}>
              <Search size={14} style={{ color: 'var(--muted)' }} />
              <input
                value={apiQuery}
                onChange={(e) => setApiQuery(e.target.value)}
                placeholder="Filter classes, properties, methods, functions, enums…"
                className="flex-1 bg-transparent border-0 outline-none text-xs"
                style={{ color: 'var(--text)' }}
              />
            </div>
            <div className="flex flex-wrap gap-1.5">
              {([
                ['all', 'All'],
                ['classes', `Classes (${classes.length})`],
                ['interfaces', `Interfaces (${interfaces.length})`],
                ['functions', `Functions (${functions.length})`],
                ['enums', `Enums (${enums.length})`],
                ['constants', `Constants (${constants.length})`],
              ] as const)
                .filter(([k]) => {
                  if (k === 'all') return true;
                  if (k === 'classes') return classes.length > 0;
                  if (k === 'interfaces') return interfaces.length > 0;
                  if (k === 'functions') return functions.length > 0;
                  if (k === 'enums') return enums.length > 0;
                  if (k === 'constants') return constants.length > 0;
                  return true;
                })
                .map(([k, lbl]) => (
                  <button
                    key={k}
                    type="button"
                    onClick={() => setApiKind(k)}
                    className="px-2.5 py-1 rounded text-[11px] font-medium cursor-pointer border"
                    style={{
                      background: apiKind === k ? 'var(--accent-soft)' : 'transparent',
                      borderColor: apiKind === k ? 'color-mix(in srgb, var(--accent) 45%, var(--border))' : 'var(--border)',
                      color: apiKind === k ? 'var(--accent)' : 'var(--secondary)',
                    }}
                  >
                    {lbl}
                  </button>
                ))}
            </div>
            {internalFunctions.length > 0 && (
              <label className="inline-flex items-center gap-1.5 text-[11px] cursor-pointer whitespace-nowrap" style={{ color: 'var(--muted)' }}>
                <input
                  type="checkbox"
                  checked={showInternal}
                  onChange={(e) => setShowInternal(e.target.checked)}
                />
                Show internal ({internalFunctions.length})
              </label>
            )}
          </div>

          {!hasApiMatches && (
            <div className="p-8 text-center rounded-[var(--radius-md)] border text-sm" style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--muted)' }}>
              No API symbols match your filter.
            </div>
          )}

          {/* Classes */}
          {filteredClasses.length > 0 && (
            <section className="space-y-4">
              <h2 className="text-lg font-semibold m-0">Classes</h2>
              {filteredClasses.map((cls: any) => (
                <details
                  key={`${cls.file}-${cls.name}`}
                  id={`sym-class-${cls.name}`}
                  open
                  className="scroll-mt-32 rounded-[var(--radius-md)] border overflow-hidden"
                  style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
                >
                  <summary className="px-4 py-3 cursor-pointer flex flex-wrap items-center justify-between gap-2 font-code text-sm" style={{ background: 'var(--raised)' }}>
                    <div className="flex flex-wrap items-center gap-1.5">
                      <span style={{ color: 'var(--syntax-keyword)' }}>class</span>
                      <span className="font-semibold" style={{ color: 'var(--syntax-type)' }}>{cls.name}</span>
                      {cls.extends && <span className="text-xs" style={{ color: 'var(--muted)' }}>extends {cls.extends}</span>}
                      {cls.implements?.length > 0 && (
                        <span className="text-xs" style={{ color: 'var(--muted)' }}>implements {cls.implements.join(', ')}</span>
                      )}
                    </div>
                    <span className="text-[11px] flex items-center gap-2" style={{ color: 'var(--muted)' }}>
                      {cls.properties?.length || 0} props · {cls.methods?.length || 0} methods · {cls.file}:{cls.line}
                      <ChevronDown size={14} />
                    </span>
                  </summary>

                  <div className="p-4 space-y-5 border-t" style={{ borderColor: 'var(--border)' }}>
                    {cls.doc && <p className="text-sm leading-relaxed m-0" style={{ color: 'var(--secondary)' }}>{cls.doc}</p>}

                    {/* Properties table */}
                    {(cls.properties?.length || 0) > 0 && (
                      <div>
                        <div className="text-[10px] font-semibold uppercase tracking-wider mb-2" style={{ color: 'var(--muted)' }}>
                          Properties ({cls.properties.length})
                        </div>
                        <div className="rounded-[var(--radius-sm)] border overflow-x-auto" style={{ borderColor: 'var(--border)' }}>
                          <table className="w-full text-xs border-collapse">
                            <thead>
                              <tr className="text-[10px] uppercase tracking-wider border-b" style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--muted)' }}>
                                <th className="text-left px-3 py-2 font-medium">Property</th>
                                <th className="text-left px-3 py-2 font-medium">Type</th>
                                <th className="text-left px-3 py-2 font-medium">Default</th>
                                <th className="text-left px-3 py-2 font-medium">Description</th>
                              </tr>
                            </thead>
                            <tbody>
                              {cls.properties.map((p: PropMeta) => (
                                <tr key={`${p.name}-${p.line}`} className="border-b last:border-b-0" style={{ borderColor: 'var(--border)' }}>
                                  <td className="px-3 py-2 font-code whitespace-nowrap">
                                    <span style={{ color: 'var(--muted)' }}>{p.vis} {p.static ? 'static ' : ''}</span>
                                    <span style={{ color: 'var(--syntax-var)' }}>{p.name}</span>
                                  </td>
                                  <td className="px-3 py-2 font-code whitespace-nowrap" style={{ color: 'var(--syntax-type)' }}>{p.type}</td>
                                  <td className="px-3 py-2 font-code whitespace-nowrap" style={{ color: 'var(--muted)' }}>{p.defaultVal || '—'}</td>
                                  <td className="px-3 py-2 text-[11px]" style={{ color: 'var(--secondary)' }}>{p.doc || '—'}</td>
                                </tr>
                              ))}
                            </tbody>
                          </table>
                        </div>
                      </div>
                    )}

                    {/* Methods */}
                    {(cls.methods?.length || 0) > 0 && (
                      <div>
                        <div className="text-[10px] font-semibold uppercase tracking-wider mb-2" style={{ color: 'var(--muted)' }}>
                          Methods ({cls.methods.length})
                        </div>
                        <div className="space-y-2.5">
                          {cls.methods.map((m: MethodMeta) => (
                            <MethodCard key={`${m.name}-${m.line}`} m={m} />
                          ))}
                        </div>
                      </div>
                    )}
                  </div>
                </details>
              ))}
            </section>
          )}

          {/* Interfaces */}
          {filteredInterfaces.length > 0 && (
            <section className="space-y-4">
              <h2 className="text-lg font-semibold m-0">Interfaces</h2>
              {filteredInterfaces.map((ifc: any) => (
                <div
                  key={`${ifc.file}-${ifc.name}`}
                  id={`sym-iface-${ifc.name}`}
                  className="scroll-mt-32 rounded-[var(--radius-md)] border overflow-hidden"
                  style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
                >
                  <div className="px-4 py-3 flex flex-wrap items-center justify-between gap-2 font-code text-sm border-b" style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}>
                    <span>
                      <span style={{ color: 'var(--syntax-keyword)' }}>interface</span>{' '}
                      <span className="font-semibold" style={{ color: 'var(--cyan)' }}>{ifc.name}</span>
                    </span>
                    <span className="text-[11px]" style={{ color: 'var(--muted)' }}>{ifc.file}:{ifc.line}</span>
                  </div>
                  <div className="p-4 space-y-2.5">
                    {ifc.doc && <p className="text-xs m-0 mb-2" style={{ color: 'var(--secondary)' }}>{ifc.doc}</p>}
                    {(ifc.methods || []).map((m: MethodMeta) => (
                      <MethodCard key={`${m.name}-${m.line}`} m={m} />
                    ))}
                  </div>
                </div>
              ))}
            </section>
          )}

          {/* Public Functions */}
          {filteredFunctions.length > 0 && (
            <section className="space-y-3">
              <h2 className="text-lg font-semibold m-0">Functions</h2>
              <div className="space-y-3">
                {filteredFunctions.map((fn: any) => (
                  <div
                    key={`${fn.file}-${fn.name}-${fn.line}`}
                    id={`sym-fn-${fn.name}`}
                    className="scroll-mt-32 rounded-[var(--radius-md)] border p-4"
                    style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
                  >
                    <div className="flex flex-wrap items-center justify-between gap-2 mb-1.5">
                      <div className="flex flex-wrap items-center gap-2">
                        <code className="text-xs sm:text-[13px] font-semibold font-code" style={{ color: 'var(--syntax-function)' }}>
                          function {fn.sig}
                        </code>
                        {fn.returnType && fn.returnType !== 'mixed' && (
                          <span className="text-[10px] font-code px-1.5 py-0.5 rounded border" style={{ borderColor: 'var(--border)', color: 'var(--syntax-type)' }}>
                            → {fn.returnType}
                          </span>
                        )}
                      </div>
                      <span className="font-code text-[10px]" style={{ color: 'var(--muted)' }}>{fn.file}:{fn.line}</span>
                    </div>
                    {fn.doc && <p className="text-xs leading-relaxed m-0" style={{ color: 'var(--secondary)' }}>{fn.doc}</p>}
                    <ParamTable params={fn.params} />
                    <ThrowsBadges throwsList={fn.throws} />
                  </div>
                ))}
              </div>
            </section>
          )}

          {/* Internal Helpers (only when toggled or searched) */}
          {filteredInternals.length > 0 && (
            <section className="space-y-3">
              <h2 className="text-sm font-semibold uppercase tracking-wider m-0" style={{ color: 'var(--muted)' }}>
                Internal helpers ({filteredInternals.length})
              </h2>
              <div className="rounded-[var(--radius-md)] border divide-y" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
                {filteredInternals.map((fn: any) => (
                  <div key={`${fn.file}-${fn.name}-${fn.line}`} className="px-4 py-2.5" style={{ borderColor: 'var(--border)' }}>
                    <div className="flex justify-between gap-2 flex-wrap">
                      <code className="text-xs" style={{ color: 'var(--muted)' }}>function {fn.sig}</code>
                      <span className="font-code text-[10px]" style={{ color: 'var(--muted)' }}>{fn.file}:{fn.line}</span>
                    </div>
                    {fn.doc && <p className="text-[11px] m-0 mt-0.5" style={{ color: 'var(--muted)' }}>{fn.doc}</p>}
                  </div>
                ))}
              </div>
            </section>
          )}

          {/* Enums */}
          {filteredEnums.length > 0 && (
            <section className="space-y-3">
              <h2 className="text-lg font-semibold m-0">Enums</h2>
              <div className="grid sm:grid-cols-2 gap-3">
                {filteredEnums.map((en: any) => (
                  <div
                    key={en.name}
                    id={`sym-enum-${en.name}`}
                    className="scroll-mt-32 rounded-[var(--radius-md)] border p-4"
                    style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
                  >
                    <div className="flex items-center justify-between gap-2 mb-1">
                      <div className="font-code text-sm font-semibold" style={{ color: 'var(--syntax-type)' }}>
                        enum {en.name}
                      </div>
                      <span className="font-code text-[10px]" style={{ color: 'var(--muted)' }}>{en.file}:{en.line}</span>
                    </div>
                    {en.doc && <p className="text-xs m-0 mb-2.5" style={{ color: 'var(--secondary)' }}>{en.doc}</p>}
                    <div className="space-y-1">
                      {(en.cases || []).map((c: any) => {
                        const cname = typeof c === 'string' ? c : c.name;
                        const cval = typeof c === 'string' ? '' : c.value;
                        const cdoc = typeof c === 'string' ? '' : c.doc;
                        return (
                          <div key={cname} className="font-code text-xs flex flex-wrap items-baseline gap-2 px-2 py-1 rounded" style={{ background: 'var(--raised)' }}>
                            <span style={{ color: 'var(--text)' }}>{cname}</span>
                            {cval && <span style={{ color: 'var(--syntax-number)' }}>= {cval}</span>}
                            {cdoc && <span className="font-ui text-[11px]" style={{ color: 'var(--muted)' }}>— {cdoc}</span>}
                          </div>
                        );
                      })}
                    </div>
                  </div>
                ))}
              </div>
            </section>
          )}

          {/* Constants */}
          {filteredConstants.length > 0 && (
            <section className="space-y-3">
              <h2 className="text-lg font-semibold m-0">Constants</h2>
              <div className="rounded-[var(--radius-md)] border overflow-x-auto" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
                <table className="w-full text-xs border-collapse">
                  <thead>
                    <tr className="text-[10px] uppercase tracking-wider border-b" style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--muted)' }}>
                      <th className="text-left px-4 py-2 font-medium">Name</th>
                      <th className="text-left px-4 py-2 font-medium">Value</th>
                      <th className="text-left px-4 py-2 font-medium">Description</th>
                      <th className="text-right px-4 py-2 font-medium">Location</th>
                    </tr>
                  </thead>
                  <tbody>
                    {filteredConstants.map((c: any) => (
                      <tr key={c.name} id={`sym-const-${c.name}`} className="scroll-mt-32 border-b last:border-b-0" style={{ borderColor: 'var(--border)' }}>
                        <td className="px-4 py-2.5 font-code font-semibold whitespace-nowrap" style={{ color: 'var(--syntax-number)' }}>{c.name}</td>
                        <td className="px-4 py-2.5 font-code whitespace-nowrap" style={{ color: 'var(--text)' }}>{c.value || '—'}</td>
                        <td className="px-4 py-2.5 text-[11px]" style={{ color: 'var(--secondary)' }}>{c.doc || '—'}</td>
                        <td className="px-4 py-2.5 font-code text-[10px] text-right whitespace-nowrap" style={{ color: 'var(--muted)' }}>{c.file}:{c.line}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            </section>
          )}
        </div>
      )}

      {/* ---------------- EXAMPLES TAB ---------------- */}
      {tab === 'examples' && (
        <div className="space-y-6">
          {(pkg.examples || []).map((ex: any, idx: number) => (
            <article key={`${ex.file}-${idx}`} className="rounded-[var(--radius-md)] border p-4" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
              <div className="flex flex-wrap items-start justify-between gap-2 mb-2">
                <div>
                  <h3 className="text-sm font-semibold m-0 capitalize" style={{ color: 'var(--text)' }}>{ex.title}</h3>
                  {ex.note && <p className="text-xs m-0 mt-0.5" style={{ color: 'var(--muted)' }}>{ex.note}</p>}
                </div>
                <button
                  type="button"
                  onClick={() => bridge.sendToPlayground({ code: ex.code, filename: ex.file, autoRun: true })}
                  className="inline-flex items-center gap-1 px-2.5 py-1 rounded text-xs font-medium cursor-pointer border"
                  style={{ borderColor: 'color-mix(in srgb, var(--cyan) 40%, transparent)', color: 'var(--cyan)', background: 'var(--raised)' }}
                >
                  Send to Playground <ArrowUpRight size={13} />
                </button>
              </div>
              <HphpCodeBlock code={ex.code} caption={ex.file} showLineNumbers />
            </article>
          ))}
        </div>
      )}

      {/* ---------------- SOURCE TAB ---------------- */}
      {tab === 'source' && (
        <div className="space-y-3">
          {files.length > 1 && (
            <div className="flex flex-wrap gap-1.5">
              {files.map((f, idx) => (
                <button
                  key={f.rel}
                  type="button"
                  onClick={() => setActiveFileIdx(idx)}
                  className="font-code text-xs px-3 py-1.5 rounded-[var(--radius-sm)] border cursor-pointer"
                  style={{
                    background: idx === activeFileIdx ? 'var(--accent-soft)' : 'var(--surface)',
                    borderColor: idx === activeFileIdx ? 'color-mix(in srgb, var(--accent) 45%, var(--border))' : 'var(--border)',
                    color: idx === activeFileIdx ? 'var(--accent)' : 'var(--secondary)',
                  }}
                >
                  {f.rel} <span style={{ color: 'var(--muted)' }}>({f.lines}L)</span>
                </button>
              ))}
            </div>
          )}
          {activeFile && (
            <div>
              <p className="text-xs mb-2" style={{ color: 'var(--muted)' }}>
                {activeFile.truncated
                  ? `Showing first 1,500 of ${activeFile.lines} lines from `
                  : `Showing all ${activeFile.lines} lines from `}
                <code>packages/lib/{pkg.name}/{activeFile.rel}</code>. Hover any symbol for quick docs.
              </p>
              <HphpCodeBlock code={activeFile.content || '// empty file'} caption={activeFile.rel} showLineNumbers />
            </div>
          )}
        </div>
      )}
    </div>
  );
}
