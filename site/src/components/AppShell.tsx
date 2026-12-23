import React, { useEffect, useMemo, useRef, useState } from 'react';
import {
  Search, Sun, Moon, Trophy, Github, X, LogOut, Menu,
  BookOpen, Terminal, Package, Code2, Check, ArrowRight, Sparkles, User as UserIcon,
} from 'lucide-react';
import { appStore, ACHIEVEMENTS, computeXP } from '@/lib/appStore';
import { useAppState } from '@/lib/useAppState';
import builtinsRaw from '@/generated/builtins.json';
import packagesRaw from '@/generated/packages.json';

interface SearchEntry {
  title: string;
  subtitle: string;
  href: string;
  kind: 'Learn' | 'Builtin' | 'Package' | 'Action';
  action?: () => void;
}

const BUILTIN_SEARCH = (builtinsRaw as Array<{ name: string; sig: string; desc: string }>).map((b) => ({
  title: `${b.name}()`,
  subtitle: b.sig,
  href: `/reference/builtins/${b.name}/`,
  kind: 'Builtin' as const,
}));

const PKG_SEARCH = (packagesRaw as Array<{ name: string; description: string; source: string }>).map((p) => ({
  title: p.name,
  subtitle: `${p.source} · ${p.description}`,
  href: `/packages/${p.name}/`,
  kind: 'Package' as const,
}));

export interface AppShellProps {
  active?: 'home' | 'learn' | 'reference' | 'packages' | 'playground' | 'account';
  slim?: boolean;
  lessonLinks?: Array<{ title: string; subtitle: string; href: string }>;
}

export default function AppShell({ active = 'home', slim = false, lessonLinks = [] }: AppShellProps) {
  const state = useAppState();
  const [menuOpen, setMenuOpen] = useState(false);
  const [userMenuOpen, setUserMenuOpen] = useState(false);
  const [query, setQuery] = useState('');
  const [activeIdx, setActiveIdx] = useState(0);
  const searchInputRef = useRef<HTMLInputElement>(null);

  // Auth form state
  const [authUser, setAuthUser] = useState('');
  const [authEmail, setAuthEmail] = useState('');
  const [authPw, setAuthPw] = useState('');
  const [authErr, setAuthErr] = useState('');
  const [authBusy, setAuthBusy] = useState(false);
  const [showPw, setShowPw] = useState(false);

  const xp = computeXP(state.progress);
  const unlockedCount = Object.keys(state.progress.achievements).length;

  // Global Cmd/Ctrl+K and Escape shortcuts
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 'k') {
        e.preventDefault();
        appStore.setPaletteOpen(!appStore.getSnapshot().paletteOpen);
      } else if (e.key === 'Escape') {
        if (appStore.getSnapshot().paletteOpen) appStore.setPaletteOpen(false);
        else if (appStore.getSnapshot().authOpen) appStore.closeAuth();
        else if (appStore.getSnapshot().drawerOpen) appStore.setDrawerOpen(false);
        else setUserMenuOpen(false);
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  useEffect(() => {
    if (state.paletteOpen) {
      setQuery('');
      setActiveIdx(0);
      setTimeout(() => searchInputRef.current?.focus(), 20);
    }
  }, [state.paletteOpen]);

  const allEntries = useMemo<SearchEntry[]>(() => {
    const actions: SearchEntry[] = [
      { title: 'Open Playground IDE', subtitle: 'Full-screen CodeMirror 6 workspace', href: '/playground/', kind: 'Action' },
      { title: 'Account overview', subtitle: 'Profile, progress, saved projects & security', href: '/account/', kind: 'Action' },
      { title: 'Switch Light / Dark theme', subtitle: `Current: ${state.theme}`, href: '#', kind: 'Action', action: () => appStore.toggleTheme() },
      { title: 'Installation', subtitle: '.deb, AppImage, winget, .exe', href: '/#install', kind: 'Action' },
    ];
    const lessons: SearchEntry[] = lessonLinks.map((l) => ({ ...l, kind: 'Learn' }));
    return [...actions, ...lessons, ...PKG_SEARCH, ...BUILTIN_SEARCH];
  }, [state.theme, lessonLinks]);

  const filtered = useMemo(() => {
    const q = query.trim().toLowerCase();
    if (!q) return allEntries.slice(0, 12);
    const hits: Array<[number, SearchEntry]> = [];
    for (const item of allEntries) {
      const t = item.title.toLowerCase();
      const s = item.subtitle.toLowerCase();
      let score = 0;
      if (t === q || t === q + '()') score = 100;
      else if (t.startsWith(q)) score = 70;
      else if (t.includes(q)) score = 45;
      else if (s.includes(q)) score = 20;
      if (score > 0) hits.push([score, item]);
    }
    hits.sort((a, b) => b[0] - a[0] || a[1].title.localeCompare(b[1].title));
    return hits.slice(0, 20).map((x) => x[1]);
  }, [query, allEntries]);

  function activateEntry(entry: SearchEntry) {
    appStore.setPaletteOpen(false);
    if (entry.action) entry.action();
    else window.location.href = entry.href;
  }

  async function submitAuth(e: React.FormEvent) {
    e.preventDefault();
    setAuthErr('');
    if (!authEmail.trim() || !authPw) {
      setAuthErr('Please fill in all required fields.');
      return;
    }
    if (state.authMode === 'register' && authPw.length < 8) {
      setAuthErr('Password must be at least 8 characters.');
      return;
    }
    setAuthBusy(true);
    try {
      const url = state.authMode === 'register' ? '/api/auth/register' : '/api/auth/login';
      const body =
        state.authMode === 'register'
          ? { username: authUser.trim(), email: authEmail.trim(), password: authPw }
          : { identifier: authEmail.trim(), password: authPw };
      const res = await fetch(url, {
        method: 'POST',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(body),
      });
      const data = await res.json().catch(() => ({}));
      if (!res.ok || !data.success) {
        setAuthErr(data.error || 'Authentication failed.');
        return;
      }
      setAuthPw('');
      await appStore.completeAuth(data.user, data.progress);
    } catch {
      setAuthErr('Could not reach the account server.');
    } finally {
      setAuthBusy(false);
    }
  }

  const navItems: Array<{ key: AppShellProps['active']; label: string; href: string }> = [
    { key: 'learn', label: 'Learn', href: '/learn/' },
    { key: 'reference', label: 'Reference', href: '/reference/' },
    { key: 'packages', label: 'Packages', href: '/packages/' },
    { key: 'playground', label: 'Playground', href: '/playground/' },
  ];

  return (
    <>
      <header
        className={`sticky top-0 z-40 border-b ${slim ? 'h-12' : 'h-16'}`}
        style={{ background: 'var(--bg)', borderColor: 'var(--border)' }}
      >
        <div className="mx-auto flex h-full max-w-[1440px] items-center justify-between gap-4 px-4 sm:px-6">
          <div className="flex items-center gap-6 min-w-0">
            <a
              href="/"
              className="flex items-center gap-2.5 shrink-0 no-underline"
              style={{ color: 'var(--text)' }}
            >
              <img src="/images/hphp-logo.png" alt="HolyPHP" className="hphp-mark h-7 w-auto object-contain" />
              <span className="font-display font-bold tracking-tight text-[15px]">HolyPHP</span>
              <span
                className="hidden sm:inline-flex items-center rounded-full px-2 py-0.5 text-[11px] font-code border"
                style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--muted)' }}
              >
                v2.4.0
              </span>
            </a>

            <nav className="hidden md:flex items-center h-full gap-1" aria-label="Primary">
              {navItems.map((it) => {
                const isActive = active === it.key;
                return (
                  <a
                    key={it.key}
                    href={it.href}
                    className={`relative flex items-center h-full px-3 text-sm font-medium no-underline transition-colors ${slim ? 'py-2' : 'py-5'}`}
                    style={{ color: isActive ? 'var(--accent)' : 'var(--secondary)' }}
                  >
                    {it.label}
                    {isActive && (
                      <span
                        className="absolute bottom-[-1px] left-3 right-3 h-[2px]"
                        style={{ background: 'var(--accent)' }}
                      />
                    )}
                  </a>
                );
              })}
            </nav>
          </div>

          <div className="flex items-center gap-2 shrink-0">
            <button
              type="button"
              onClick={() => appStore.setPaletteOpen(true)}
              className="hidden sm:inline-flex items-center gap-2.5 h-8 px-3 rounded-[var(--radius-sm)] border text-xs transition-colors cursor-pointer"
              style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--muted)' }}
              aria-label="Search documentation"
            >
              <Search size={14} strokeWidth={1.75} />
              <span className="hidden lg:inline">Search…</span>
              <kbd
                className="px-1.5 py-0.5 rounded text-[10px] border"
                style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--secondary)' }}
              >
                ⌘K
              </kbd>
            </button>

            <button
              type="button"
              onClick={() => appStore.toggleTheme()}
              className="inline-flex items-center justify-center w-8 h-8 rounded-[var(--radius-sm)] border cursor-pointer transition-colors"
              style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--secondary)' }}
              aria-label="Toggle color theme"
              title="Toggle light/dark theme"
            >
              {state.theme === 'dark' ? <Sun size={15} strokeWidth={1.75} /> : <Moon size={15} strokeWidth={1.75} />}
            </button>

            <button
              type="button"
              onClick={() => appStore.setDrawerOpen(true)}
              className="inline-flex items-center justify-center gap-1.5 h-8 px-2.5 rounded-[var(--radius-sm)] border cursor-pointer text-xs font-medium"
              style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--secondary)' }}
              aria-label="Achievements"
              title="View progress and achievements"
            >
              <Trophy size={14} strokeWidth={1.75} style={{ color: unlockedCount > 0 ? 'var(--accent)' : undefined }} />
              <span className="hidden lg:inline tabular-nums">{xp} XP</span>
            </button>

            <a
              href="https://github.com/Elifoxcoder/holyphp"
              target="_blank"
              rel="noopener"
              className="hidden sm:inline-flex items-center justify-center w-8 h-8 rounded-[var(--radius-sm)] border no-underline"
              style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--secondary)' }}
              aria-label="GitHub repository"
            >
              <Github size={15} strokeWidth={1.75} />
            </a>

            {state.user ? (
              <div className="relative">
                <button
                  type="button"
                  onClick={() => setUserMenuOpen((v) => !v)}
                  className="inline-flex items-center gap-2 h-8 px-2.5 rounded-[var(--radius-sm)] border text-xs font-medium cursor-pointer"
                  style={{ background: 'var(--accent-soft)', borderColor: 'color-mix(in srgb, var(--accent) 40%, var(--border))', color: 'var(--accent)' }}
                >
                  {state.user.avatarUrl ? (
                    <img
                      src={state.user.avatarUrl}
                      alt={state.user.username}
                      className="w-5 h-5 rounded-full object-cover"
                    />
                  ) : (
                    <span className="font-code uppercase">{state.user.username.slice(0, 2)}</span>
                  )}
                  {state.user.avatarUrl && (
                    <span className="hidden sm:inline max-w-[96px] truncate">{state.user.username}</span>
                  )}
                </button>
                {userMenuOpen && (
                  <div
                    className="absolute right-0 top-10 w-56 rounded-[var(--radius-md)] border p-1.5 z-50"
                    style={{ background: 'var(--raised)', borderColor: 'var(--border-high)', boxShadow: '0 16px 40px rgba(0,0,0,0.4)' }}
                  >
                    <a
                      href="/account/"
                      onClick={() => setUserMenuOpen(false)}
                      className="block px-2.5 py-2 border-b mb-1 no-underline rounded-t hover:bg-[var(--hover)]"
                      style={{ borderColor: 'var(--border)' }}
                    >
                      <div className="text-xs font-semibold truncate" style={{ color: 'var(--text)' }}>{state.user.username}</div>
                      <div className="text-[11px] truncate" style={{ color: 'var(--muted)' }}>{state.user.email}</div>
                    </a>
                    <a
                      href="/account/"
                      onClick={() => setUserMenuOpen(false)}
                      className="flex w-full items-center gap-2 rounded px-2.5 py-1.5 text-xs no-underline hover:bg-[var(--hover)]"
                      style={{ color: 'var(--text)' }}
                    >
                      <UserIcon size={13} /> Account overview
                    </a>
                    <button
                      type="button"
                      onClick={() => { setUserMenuOpen(false); appStore.setDrawerOpen(true); }}
                      className="flex w-full items-center gap-2 rounded px-2.5 py-1.5 text-xs cursor-pointer text-left"
                      style={{ color: 'var(--text)' }}
                    >
                      <Trophy size={13} /> Achievements ({unlockedCount}/12)
                    </button>
                    <a
                      href="/playground/"
                      className="flex w-full items-center gap-2 rounded px-2.5 py-1.5 text-xs no-underline"
                      style={{ color: 'var(--text)' }}
                    >
                      <Terminal size={13} /> Playground IDE
                    </a>
                    <button
                      type="button"
                      onClick={() => { setUserMenuOpen(false); appStore.logout(); }}
                      className="flex w-full items-center gap-2 rounded px-2.5 py-1.5 text-xs cursor-pointer text-left mt-1 border-t pt-2"
                      style={{ color: 'var(--error)', borderColor: 'var(--border)' }}
                    >
                      <LogOut size={13} /> Sign out
                    </button>
                  </div>
                )}
              </div>
            ) : (
              <button
                type="button"
                onClick={() => appStore.openAuth('login')}
                className="inline-flex items-center h-8 px-3 rounded-[var(--radius-sm)] text-xs font-semibold cursor-pointer"
                style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
              >
                Log in
              </button>
            )}

            <button
              type="button"
              onClick={() => setMenuOpen((v) => !v)}
              className="md:hidden inline-flex items-center justify-center w-8 h-8 rounded-[var(--radius-sm)] border cursor-pointer"
              style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--text)' }}
              aria-label="Toggle navigation"
            >
              {menuOpen ? <X size={16} /> : <Menu size={16} />}
            </button>
          </div>
        </div>

        {/* Mobile Nav */}
        {menuOpen && (
          <div
            className="md:hidden border-b px-4 py-3 flex flex-col gap-1"
            style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
          >
            {navItems.map((it) => (
              <a
                key={it.key}
                href={it.href}
                className="px-3 py-2 rounded text-sm font-medium no-underline"
                style={{ color: active === it.key ? 'var(--accent)' : 'var(--text)' }}
              >
                {it.label}
              </a>
            ))}
            <button
              type="button"
              onClick={() => { setMenuOpen(false); appStore.setPaletteOpen(true); }}
              className="mt-1 flex items-center gap-2 px-3 py-2 rounded border text-sm text-left cursor-pointer"
              style={{ borderColor: 'var(--border)', color: 'var(--muted)' }}
            >
              <Search size={14} /> Search documentation…
            </button>
          </div>
        )}
      </header>

      {/* Command Palette (⌘K) */}
      {state.paletteOpen && (
        <div
          className="fixed inset-0 z-50 flex items-start justify-center pt-[10vh] px-4"
          style={{ background: 'rgba(0,0,0,0.65)' }}
          onClick={() => appStore.setPaletteOpen(false)}
          role="dialog"
          aria-modal="true"
          aria-label="Search HolyPHP"
        >
          <div
            className="w-full max-w-[640px] rounded-[var(--radius-lg)] border overflow-hidden"
            style={{ background: 'var(--surface)', borderColor: 'var(--border-high)', boxShadow: '0 24px 64px rgba(0,0,0,0.5)' }}
            onClick={(e) => e.stopPropagation()}
          >
            <div className="flex items-center gap-3 px-4 py-3 border-b" style={{ borderColor: 'var(--border)' }}>
              <Search size={16} style={{ color: 'var(--muted)' }} />
              <input
                ref={searchInputRef}
                value={query}
                onChange={(e) => { setQuery(e.target.value); setActiveIdx(0); }}
                onKeyDown={(e) => {
                  if (e.key === 'ArrowDown') { e.preventDefault(); setActiveIdx((i) => (i + 1) % Math.max(1, filtered.length)); }
                  else if (e.key === 'ArrowUp') { e.preventDefault(); setActiveIdx((i) => (i - 1 + Math.max(1, filtered.length)) % Math.max(1, filtered.length)); }
                  else if (e.key === 'Enter' && filtered[activeIdx]) { e.preventDefault(); activateEntry(filtered[activeIdx]); }
                }}
                placeholder="Search lessons, 595 builtins, 60 packages…"
                className="flex-1 bg-transparent border-0 outline-none text-sm"
                style={{ color: 'var(--text)' }}
              />
              <kbd
                className="px-1.5 py-0.5 rounded text-[10px] border cursor-pointer"
                style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--muted)' }}
                onClick={() => appStore.setPaletteOpen(false)}
              >
                Esc
              </kbd>
            </div>
            <div className="max-h-[380px] overflow-y-auto p-2">
              {filtered.length === 0 ? (
                <div className="py-10 text-center text-sm" style={{ color: 'var(--muted)' }}>
                  No results for “{query}”.
                </div>
              ) : (
                filtered.map((item, idx) => (
                  <button
                    key={`${item.kind}-${item.title}-${idx}`}
                    type="button"
                    onClick={() => activateEntry(item)}
                    className="flex w-full items-center justify-between gap-3 px-3 py-2 rounded-[var(--radius-sm)] text-left cursor-pointer"
                    style={{
                      background: idx === activeIdx ? 'var(--accent-soft)' : 'transparent',
                      color: idx === activeIdx ? 'var(--accent)' : 'var(--text)',
                    }}
                  >
                    <div className="flex items-center gap-2.5 min-w-0">
                      <span style={{ color: idx === activeIdx ? 'var(--accent)' : 'var(--muted)' }}>
                        {item.kind === 'Learn' ? <BookOpen size={14} /> : item.kind === 'Package' ? <Package size={14} /> : item.kind === 'Builtin' ? <Code2 size={14} /> : <ArrowRight size={14} />}
                      </span>
                      <div className="min-w-0">
                        <div className={`text-sm font-medium truncate ${item.kind === 'Builtin' || item.kind === 'Package' ? 'font-code' : ''}`}>
                          {item.title}
                        </div>
                        <div className="text-[11px] truncate" style={{ color: 'var(--muted)' }}>{item.subtitle}</div>
                      </div>
                    </div>
                    <span
                      className="text-[10px] font-medium px-2 py-0.5 rounded-full border shrink-0"
                      style={{ borderColor: 'var(--border)', color: 'var(--secondary)', background: 'var(--raised)' }}
                    >
                      {item.kind}
                    </span>
                  </button>
                ))
              )}
            </div>
            <div
              className="flex items-center justify-between px-4 py-2 border-t text-[11px]"
              style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--muted)' }}
            >
              <span>↑↓ Navigate · ↵ Open · Esc Close</span>
              <span>595 builtins · 60 packages</span>
            </div>
          </div>
        </div>
      )}

      {/* Auth Modal */}
      {state.authOpen && (
        <div
          className="fixed inset-0 z-50 flex items-center justify-center px-4"
          style={{ background: 'rgba(0,0,0,0.68)' }}
          onClick={() => appStore.closeAuth()}
          role="dialog"
          aria-modal="true"
        >
          <div
            className="w-full max-w-[420px] rounded-[var(--radius-lg)] border p-6"
            style={{ background: 'var(--surface)', borderColor: 'var(--border-high)', boxShadow: '0 24px 64px rgba(0,0,0,0.5)' }}
            onClick={(e) => e.stopPropagation()}
          >
            <div className="flex items-start justify-between gap-3 mb-4">
              <div>
                <img src="/images/hphp-logo.png" alt="HolyPHP" className="hphp-mark h-7 w-auto object-contain mb-2" />
                <h2 className="text-xl font-bold m-0">{state.authMode === 'register' ? 'Create account' : 'Log in'}</h2>
                <p className="text-xs mt-1 m-0" style={{ color: 'var(--muted)' }}>{state.authReason}</p>
              </div>
              <button
                type="button"
                onClick={() => appStore.closeAuth()}
                className="p-1 rounded cursor-pointer"
                style={{ color: 'var(--muted)' }}
                aria-label="Close"
              >
                <X size={18} />
              </button>
            </div>

            <button
              type="button"
              onClick={() => appStore.startGithubLogin()}
              disabled={!state.githubEnabled}
              title={state.githubEnabled ? 'Sign in with your GitHub account' : 'GitHub OAuth is not configured on this server'}
              className="w-full h-10 mb-4 rounded-[var(--radius-sm)] border flex items-center justify-center gap-2 text-sm font-medium cursor-pointer transition-colors disabled:opacity-50 disabled:cursor-not-allowed hover:border-[var(--border-high)]"
              style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
            >
              <Github size={16} />
              Continue with GitHub
            </button>

            <div className="flex items-center gap-3 mb-4 text-[11px]" style={{ color: 'var(--muted)' }}>
              <span className="h-px flex-1" style={{ background: 'var(--border)' }} />
              <span>or continue with email</span>
              <span className="h-px flex-1" style={{ background: 'var(--border)' }} />
            </div>

            <div className="grid grid-cols-2 gap-1 p-1 rounded-[var(--radius-sm)] mb-4" style={{ background: 'var(--raised)' }}>
              {(['login', 'register'] as const).map((m) => (
                <button
                  key={m}
                  type="button"
                  onClick={() => { setAuthErr(''); appStore.openAuth(m, state.authReason); }}
                  className="py-1.5 rounded text-xs font-medium cursor-pointer"
                  style={{
                    background: state.authMode === m ? 'var(--surface)' : 'transparent',
                    color: state.authMode === m ? 'var(--text)' : 'var(--muted)',
                  }}
                >
                  {m === 'login' ? 'Log in' : 'Register'}
                </button>
              ))}
            </div>

            {authErr && (
              <div
                className="mb-3 px-3 py-2 rounded-[var(--radius-sm)] border text-xs"
                style={{ background: 'color-mix(in srgb, var(--error) 12%, transparent)', borderColor: 'color-mix(in srgb, var(--error) 40%, transparent)', color: 'var(--error)' }}
              >
                {authErr}
              </div>
            )}

            <form onSubmit={submitAuth} className="space-y-3">
              {state.authMode === 'register' && (
                <div>
                  <label className="block text-xs font-medium mb-1" style={{ color: 'var(--secondary)' }}>Username</label>
                  <input
                    value={authUser}
                    onChange={(e) => setAuthUser(e.target.value)}
                    placeholder="ada_dev"
                    required
                    className="w-full h-10 px-3 rounded-[var(--radius-sm)] border text-sm outline-none"
                    style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
                  />
                </div>
              )}
              <div>
                <label className="block text-xs font-medium mb-1" style={{ color: 'var(--secondary)' }}>
                  {state.authMode === 'register' ? 'Email' : 'Email or username'}
                </label>
                <input
                  type={state.authMode === 'register' ? 'email' : 'text'}
                  value={authEmail}
                  onChange={(e) => setAuthEmail(e.target.value)}
                  placeholder="you@example.com"
                  required
                  className="w-full h-10 px-3 rounded-[var(--radius-sm)] border text-sm outline-none"
                  style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
                />
              </div>
              <div>
                <label className="block text-xs font-medium mb-1" style={{ color: 'var(--secondary)' }}>Password</label>
                <div className="relative">
                  <input
                    type={showPw ? 'text' : 'password'}
                    value={authPw}
                    onChange={(e) => setAuthPw(e.target.value)}
                    placeholder="At least 8 characters"
                    required
                    className="w-full h-10 px-3 pr-14 rounded-[var(--radius-sm)] border text-sm outline-none"
                    style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
                  />
                  <button
                    type="button"
                    onClick={() => setShowPw((v) => !v)}
                    className="absolute right-2.5 top-2.5 text-[11px] cursor-pointer"
                    style={{ color: 'var(--muted)' }}
                  >
                    {showPw ? 'Hide' : 'Show'}
                  </button>
                </div>
              </div>
              <button
                type="submit"
                disabled={authBusy}
                className="w-full h-10 rounded-[var(--radius-sm)] text-sm font-semibold cursor-pointer mt-2 disabled:opacity-60"
                style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
              >
                {authBusy ? 'Please wait…' : state.authMode === 'register' ? 'Create account' : 'Log in'}
              </button>
            </form>
          </div>
        </div>
      )}

      {/* Achievements Drawer */}
      {state.drawerOpen && (
        <div
          className="fixed inset-0 z-50 flex justify-end"
          style={{ background: 'rgba(0,0,0,0.6)' }}
          onClick={() => appStore.setDrawerOpen(false)}
          role="dialog"
          aria-modal="true"
        >
          <aside
            className="w-full max-w-[380px] h-full border-l flex flex-col"
            style={{ background: 'var(--surface)', borderColor: 'var(--border-high)' }}
            onClick={(e) => e.stopPropagation()}
          >
            <div className="flex items-center justify-between px-5 py-4 border-b" style={{ borderColor: 'var(--border)' }}>
              <div className="flex items-center gap-2">
                <Trophy size={18} style={{ color: 'var(--accent)' }} />
                <h2 className="text-base font-semibold m-0">Achievements</h2>
              </div>
              <button
                type="button"
                onClick={() => appStore.setDrawerOpen(false)}
                className="p-1 rounded cursor-pointer"
                style={{ color: 'var(--muted)' }}
                aria-label="Close"
              >
                <X size={18} />
              </button>
            </div>
            <div className="flex-1 overflow-y-auto p-5">
              <div className="grid grid-cols-3 gap-2 mb-4">
                <div className="rounded-[var(--radius-sm)] border p-2.5 text-center" style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}>
                  <div className="font-code text-lg font-bold tabular-nums" style={{ color: 'var(--accent)' }}>{xp}</div>
                  <div className="text-[11px]" style={{ color: 'var(--muted)' }}>XP</div>
                </div>
                <div className="rounded-[var(--radius-sm)] border p-2.5 text-center" style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}>
                  <div className="font-code text-lg font-bold tabular-nums">{state.progress.exercises.length}/24</div>
                  <div className="text-[11px]" style={{ color: 'var(--muted)' }}>Lessons</div>
                </div>
                <div className="rounded-[var(--radius-sm)] border p-2.5 text-center" style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}>
                  <div className="font-code text-lg font-bold tabular-nums">{unlockedCount}/12</div>
                  <div className="text-[11px]" style={{ color: 'var(--muted)' }}>Badges</div>
                </div>
              </div>
              <div className="grid grid-cols-2 gap-2.5">
                {ACHIEVEMENTS.map((a) => {
                  const date = state.progress.achievements[a.id];
                  return (
                    <div
                      key={a.id}
                      className="rounded-[var(--radius-md)] border p-3"
                      style={{
                        background: date ? 'var(--accent-soft)' : 'var(--bg)',
                        borderColor: date ? 'color-mix(in srgb, var(--accent) 45%, var(--border))' : 'var(--border)',
                      }}
                    >
                      <div className="flex items-center justify-between mb-1.5">
                        <Sparkles size={14} style={{ color: date ? 'var(--accent)' : 'var(--muted)' }} />
                        {date && <Check size={13} style={{ color: 'var(--accent)' }} />}
                      </div>
                      <div className="text-xs font-semibold" style={{ color: 'var(--text)' }}>{a.title}</div>
                      <div className="text-[11px] mt-0.5 leading-snug" style={{ color: 'var(--muted)' }}>{a.desc}</div>
                      {date && <div className="font-code text-[10px] mt-1.5" style={{ color: 'var(--accent)' }}>{date}</div>}
                    </div>
                  );
                })}
              </div>
            </div>
          </aside>
        </div>
      )}

      {/* Toasts */}
      {state.toasts.length > 0 && (
        <div className="fixed left-4 bottom-14 z-50 flex flex-col gap-2 max-w-xs pointer-events-none" aria-live="polite">
          {state.toasts.map((t) => (
            <div
              key={t.id}
              className="rounded-[var(--radius-md)] border px-3.5 py-2.5 text-xs"
              style={{
                background: 'var(--raised)',
                borderColor: t.kind === 'mint' ? 'color-mix(in srgb, var(--accent) 45%, var(--border))' : 'var(--border-high)',
                boxShadow: '0 14px 34px rgba(0,0,0,0.4)',
              }}
            >
              <div className="font-semibold" style={{ color: t.kind === 'mint' ? 'var(--accent)' : 'var(--text)' }}>{t.title}</div>
              {t.subtitle && <div className="mt-0.5" style={{ color: 'var(--muted)' }}>{t.subtitle}</div>}
            </div>
          ))}
        </div>
      )}
    </>
  );
}
