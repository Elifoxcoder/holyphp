import React, { useState } from 'react';
import { Copy, Check, ExternalLink } from 'lucide-react';

const COMMANDS = {
  linux: {
    deb: {
      label: '.deb',
      cmd: 'curl -LO https://github.com/Elifoxcoder/holyphp/releases/download/v3.0.0/holyphp_3.0.0_amd64.deb && sudo apt install ./holyphp_3.0.0_amd64.deb',
      note: 'Debian / Ubuntu x86-64. Built-in ELF64 linker & zero-libc runtime — zero external dependencies.',
      url: 'https://github.com/Elifoxcoder/holyphp/releases/download/v3.0.0/holyphp_3.0.0_amd64.deb',
    },
    standalone: {
      label: 'Standalone',
      cmd: 'curl -LO https://github.com/Elifoxcoder/holyphp/releases/download/v3.0.0/hphp-linux-x86_64 && chmod +x hphp-linux-x86_64',
      note: 'Portable single static binary containing compiler, built-in ELF64 linker, pure-HolyPHP runtime, core libraries, and offline docs.',
      url: 'https://github.com/Elifoxcoder/holyphp/releases/download/v3.0.0/hphp-linux-x86_64',
    },
  },
  windows: {
    exe: {
      label: 'Standalone .exe',
      cmd: 'curl.exe -LO https://github.com/Elifoxcoder/holyphp/releases/download/v3.0.0/hphp-windows-x86_64.exe',
      note: 'Portable Windows x64 binary with built-in PE32+ linker & zero-msvcrt runtime — zero MinGW, zero GCC, zero external linker required.',
      url: 'https://github.com/Elifoxcoder/holyphp/releases/download/v3.0.0/hphp-windows-x86_64.exe',
    },
    setup: {
      label: '.exe setup',
      cmd: 'curl.exe -LO https://github.com/Elifoxcoder/holyphp/releases/download/v3.0.0/HolyPHP-3.0.0-x64-setup.exe',
      note: 'Windows x64 installer with PATH setup and uninstaller — built-in PE32+ linker & zero-msvcrt runtime (zero MinGW/GCC required).',
      url: 'https://github.com/Elifoxcoder/holyphp/releases/download/v3.0.0/HolyPHP-3.0.0-x64-setup.exe',
    },
    winget: {
      label: 'winget',
      cmd: 'winget install hphp',
      note: 'Installs per-user on Windows x64 without admin rights.',
      url: 'https://github.com/Elifoxcoder/holyphp/releases/tag/v3.0.0',
    },
  },
};

export default function InstallWidget() {
  const [os, setOs] = useState<'linux' | 'windows'>('linux');
  const [fmt, setFmt] = useState<string>('deb');
  const [copied, setCopied] = useState(false);

  const formats = os === 'linux' ? COMMANDS.linux : COMMANDS.windows;
  const activeKey = fmt in formats ? fmt : Object.keys(formats)[0];
  const current = (formats as Record<string, { label: string; cmd: string; note: string; url: string }>)[activeKey];

  function switchOs(next: 'linux' | 'windows') {
    setOs(next);
    setFmt(next === 'linux' ? 'deb' : 'exe');
  }

  function copy() {
    navigator.clipboard?.writeText(current.cmd);
    setCopied(true);
    setTimeout(() => setCopied(false), 1500);
  }

  return (
    <section id="install" className="mx-auto max-w-[1240px] px-4 sm:px-6 pb-20">
      <div
        className="rounded-[var(--radius-lg)] border p-6 sm:p-8"
        style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
      >
        <div className="flex flex-wrap items-center justify-between gap-4 mb-5">
          <div>
            <h2 className="text-2xl font-semibold m-0">Install HolyPHP</h2>
            <p className="text-xs mt-1 mb-0" style={{ color: 'var(--muted)' }}>{current.note}</p>
          </div>
          <span
            className="font-code text-xs px-2.5 py-1 rounded-full border"
            style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--secondary)' }}
          >
            Version 3.0.0
          </span>
        </div>

        <div className="flex flex-wrap items-center gap-3 mb-4">
          <div className="inline-flex p-1 rounded-[var(--radius-sm)] border" style={{ background: 'var(--bg)', borderColor: 'var(--border)' }}>
            {(['linux', 'windows'] as const).map((k) => (
              <button
                key={k}
                type="button"
                onClick={() => switchOs(k)}
                className="px-3 py-1 rounded text-xs font-medium capitalize cursor-pointer"
                style={{
                  background: os === k ? 'var(--raised)' : 'transparent',
                  color: os === k ? 'var(--text)' : 'var(--muted)',
                }}
              >
                {k}
              </button>
            ))}
          </div>
          <span className="h-4 w-px" style={{ background: 'var(--border)' }} />
          <div className="inline-flex gap-1.5">
            {Object.entries(formats).map(([k, info]) => (
              <button
                key={k}
                type="button"
                onClick={() => setFmt(k)}
                className="px-2.5 py-1 rounded text-xs font-code border cursor-pointer"
                style={{
                  background: activeKey === k ? 'var(--accent-soft)' : 'transparent',
                  borderColor: activeKey === k ? 'color-mix(in srgb, var(--accent) 45%, var(--border))' : 'var(--border)',
                  color: activeKey === k ? 'var(--accent)' : 'var(--secondary)',
                }}
              >
                {info.label}
              </button>
            ))}
          </div>
        </div>

        <div
          className="flex items-center justify-between gap-3 rounded-[var(--radius-md)] border px-4 py-3 font-code text-xs"
          style={{ background: 'var(--editor)', borderColor: 'var(--border)' }}
        >
          <code className="flex-1 min-w-0 overflow-x-auto whitespace-nowrap py-0.5" style={{ color: 'var(--text)' }}>
            <span style={{ color: 'var(--muted)' }}>$ </span>
            {current.cmd}
          </code>
          <button
            type="button"
            onClick={copy}
            className="shrink-0 inline-flex items-center gap-1.5 px-2.5 py-1 rounded border text-[11px] font-ui cursor-pointer"
            style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--text)' }}
          >
            {copied ? <Check size={12} style={{ color: 'var(--accent)' }} /> : <Copy size={12} />}
            {copied ? 'Copied' : 'Copy'}
          </button>
        </div>

        <div className="mt-4 flex flex-wrap gap-5 text-xs">
          <a href={current.url} target="_blank" rel="noopener" className="inline-flex items-center gap-1 no-underline hover:underline" style={{ color: 'var(--cyan)' }}>
            Direct download <ExternalLink size={11} />
          </a>
          <a href="https://github.com/Elifoxcoder/holyphp/releases/tag/v3.0.0" target="_blank" rel="noopener" className="inline-flex items-center gap-1 no-underline hover:underline" style={{ color: 'var(--secondary)' }}>
            All release assets &amp; checksums <ExternalLink size={11} />
          </a>
          <a href="/reference/#cli" className="no-underline hover:underline" style={{ color: 'var(--secondary)' }}>
            CLI guide →
          </a>
        </div>
      </div>
    </section>
  );
}
