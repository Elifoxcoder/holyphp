import React, { useState } from 'react';
import { Copy, Check, ExternalLink, ChevronDown } from 'lucide-react';
import SandboxSnippet from './SandboxSnippet';

interface PkgDetailProps {
  pkg: any;
}

export default function PackageDetail({ pkg }: PkgDetailProps) {
  const [tab, setTab] = useState<'overview' | 'api' | 'examples' | 'source'>('overview');
  const [copied, setCopied] = useState(false);
  const installCmd = pkg.source === 'core' ? `import "${pkg.name}";` : `hphp install ${pkg.name}`;

  function copyInstall() {
    navigator.clipboard?.writeText(installCmd);
    setCopied(true);
    setTimeout(() => setCopied(false), 1500);
  }

  return (
    <div className="mx-auto max-w-[1160px] px-4 sm:px-6 py-10">
      <div className="text-xs font-code mb-3" style={{ color: 'var(--muted)' }}>
        <a href="/packages/" className="no-underline hover:underline" style={{ color: 'var(--cyan)' }}>Packages</a> / {pkg.name}
      </div>

      <div className="flex flex-wrap items-start justify-between gap-4 mb-5">
        <div>
          <div className="flex items-center gap-3 flex-wrap">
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
            <span className="font-code text-xs" style={{ color: 'var(--muted)' }}>v{pkg.version}</span>
          </div>
          <p className="text-sm mt-2 mb-0 max-w-2xl" style={{ color: 'var(--secondary)' }}>{pkg.description}</p>
        </div>
        <a
          href={`https://github.com/Elifoxcoder/holyphp/tree/main/packages/lib/${pkg.name}`}
          target="_blank"
          rel="noopener"
          className="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-[var(--radius-sm)] border text-xs no-underline"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--secondary)' }}
        >
          Source on GitHub <ExternalLink size={12} />
        </a>
      </div>

      {/* Install command bar */}
      <div className="flex items-center justify-between gap-3 rounded-[var(--radius-md)] border px-4 py-2.5 font-code text-xs mb-6" style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}>
        <code style={{ color: 'var(--text)' }}>
          <span style={{ color: 'var(--muted)' }}>{pkg.source === 'core' ? '' : '$ '}</span>
          {installCmd}
        </code>
        <button
          type="button"
          onClick={copyInstall}
          className="inline-flex items-center gap-1 px-2.5 py-1 rounded border text-[11px] font-ui cursor-pointer"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--text)' }}
        >
          {copied ? <Check size={12} style={{ color: 'var(--accent)' }} /> : <Copy size={12} />}
          {copied ? 'Copied' : 'Copy'}
        </button>
      </div>

      {/* Tabs */}
      <div className="flex gap-1 border-b mb-6 overflow-x-auto" style={{ borderColor: 'var(--border)' }}>
        {([
          ['overview', 'Overview'],
          ['api', `API (${pkg.symbolCount})`],
          ['examples', `Examples (${pkg.examples?.length || 0})`],
          ['source', 'Source'],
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

      {tab === 'overview' && (
        <div className="grid md:grid-cols-3 gap-6">
          <div className="md:col-span-2 space-y-4 text-sm" style={{ color: 'var(--secondary)' }}>
            <p>
              {pkg.source === 'core'
                ? `${pkg.name} is bundled directly inside the HolyPHP compiler binary. You can import it offline in any single file or project.`
                : `${pkg.name} is an official first-party HolyPHP library maintained alongside the compiler. Install it into a project with hphp install ${pkg.name}.`}
            </p>
            <pre className="p-4 rounded-[var(--radius-md)] border text-xs font-code" style={{ background: 'var(--editor)', borderColor: 'var(--border)', color: 'var(--text)' }}>
              {`import "${pkg.name}";`}
            </pre>
            <p className="text-xs" style={{ color: 'var(--muted)' }}>
              Auto-extracted from <code>packages/lib/{pkg.name}/</code>: {pkg.api.classes.length} classes, {pkg.api.functions.length} functions, {pkg.api.enums.length} enums, {pkg.api.constants.length} constants.
            </p>
          </div>
          <div className="rounded-[var(--radius-md)] border p-4 text-xs space-y-2.5" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="flex justify-between"><span style={{ color: 'var(--muted)' }}>Version</span><span className="font-code">{pkg.version}</span></div>
            <div className="flex justify-between"><span style={{ color: 'var(--muted)' }}>Category</span><span>{pkg.category}</span></div>
            <div className="flex justify-between"><span style={{ color: 'var(--muted)' }}>Entry</span><span className="font-code">{pkg.entry}</span></div>
            <div className="flex justify-between"><span style={{ color: 'var(--muted)' }}>Files</span><span className="font-code">{pkg.fileCount}</span></div>
            <div className="flex justify-between"><span style={{ color: 'var(--muted)' }}>Symbols</span><span className="font-code">{pkg.symbolCount}</span></div>
          </div>
        </div>
      )}

      {tab === 'api' && (
        <div className="space-y-6">
          {pkg.api.classes.length > 0 && (
            <section>
              <h2 className="text-lg font-semibold mb-3">Classes</h2>
              <div className="space-y-2">
                {pkg.api.classes.map((cls: any) => (
                  <details key={`${cls.file}-${cls.name}`} open className="rounded-[var(--radius-md)] border overflow-hidden" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
                    <summary className="px-4 py-2.5 cursor-pointer flex items-center justify-between font-code text-sm" style={{ background: 'var(--raised)' }}>
                      <span style={{ color: 'var(--cyan)' }}>class {cls.name}</span>
                      <span className="text-[11px] flex items-center gap-2" style={{ color: 'var(--muted)' }}>
                        {cls.methods.length} methods · {cls.file}:{cls.line}
                        <ChevronDown size={13} />
                      </span>
                    </summary>
                    <div className="p-4 space-y-2 border-t" style={{ borderColor: 'var(--border)' }}>
                      {cls.doc && <p className="text-xs mb-3 m-0" style={{ color: 'var(--secondary)' }}>{cls.doc}</p>}
                      {cls.methods.map((m: any) => (
                        <div key={`${m.name}-${m.line}`} className="py-1.5 border-b last:border-b-0" style={{ borderColor: 'var(--border)' }}>
                          <code className="text-xs" style={{ color: 'var(--syntax-function)' }}>{m.vis} {m.static ? 'static ' : ''}{m.sig}</code>
                          {m.doc && <div className="text-[11px] mt-0.5" style={{ color: 'var(--muted)' }}>{m.doc}</div>}
                        </div>
                      ))}
                    </div>
                  </details>
                ))}
              </div>
            </section>
          )}

          {pkg.api.functions.length > 0 && (
            <section>
              <h2 className="text-lg font-semibold mb-3">Functions</h2>
              <div className="rounded-[var(--radius-md)] border divide-y" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
                {pkg.api.functions.map((fn: any) => (
                  <div key={`${fn.file}-${fn.name}-${fn.line}`} className="px-4 py-2.5" style={{ borderColor: 'var(--border)' }}>
                    <div className="flex flex-wrap items-baseline justify-between gap-2">
                      <code className="text-xs font-semibold" style={{ color: 'var(--syntax-function)' }}>{fn.sig}</code>
                      <span className="font-code text-[10px]" style={{ color: 'var(--muted)' }}>{fn.file}:{fn.line}</span>
                    </div>
                    {fn.doc && <p className="text-xs mt-1 mb-0" style={{ color: 'var(--muted)' }}>{fn.doc}</p>}
                  </div>
                ))}
              </div>
            </section>
          )}

          {pkg.api.enums.length > 0 && (
            <section>
              <h2 className="text-lg font-semibold mb-3">Enums</h2>
              <div className="grid sm:grid-cols-2 gap-3">
                {pkg.api.enums.map((en: any) => (
                  <div key={en.name} className="rounded-[var(--radius-md)] border p-3.5" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
                    <div className="font-code text-xs font-semibold mb-1.5" style={{ color: 'var(--cyan)' }}>enum {en.name}</div>
                    <div className="font-code text-[11px]" style={{ color: 'var(--secondary)' }}>{en.cases.join(', ') || '(no cases)'}</div>
                  </div>
                ))}
              </div>
            </section>
          )}

          {pkg.symbolCount === 0 && (
            <p className="text-sm" style={{ color: 'var(--muted)' }}>No top-level symbols detected in source files. Inspect the Source tab directly.</p>
          )}
        </div>
      )}

      {tab === 'examples' && (
        <div>
          {pkg.examples?.length ? (
            pkg.examples.map((ex: any) => (
              <div key={ex.file} className="mb-6">
                <h3 className="text-sm font-semibold capitalize mb-2">{ex.title}</h3>
                <SandboxSnippet filename={ex.file} initialCode={ex.code} readOnly={pkg.source !== 'core'} />
              </div>
            ))
          ) : (
            <p className="text-sm" style={{ color: 'var(--muted)' }}>
              No standalone example files bundled yet for <code>{pkg.name}</code>. Use the API tab and quickstart snippet above.
            </p>
          )}
        </div>
      )}

      {tab === 'source' && (
        <div>
          <p className="text-xs mb-2" style={{ color: 'var(--muted)' }}>
            Showing {Math.min(220, pkg.sourceLines)} of {pkg.sourceLines} lines from <code>packages/lib/{pkg.name}/{pkg.entry}</code>.
          </p>
          <SandboxSnippet filename={pkg.entry} initialCode={pkg.sourcePreview || '// empty file'} readOnly />
        </div>
      )}
    </div>
  );
}
