import React, { useEffect, useState } from 'react';
import {
  ArrowRight, Check, Download, FolderCode, Github, KeyRound, LogOut,
  Shield, Sparkles, Terminal, Trash2, Trophy, User as UserIcon,
} from 'lucide-react';
import { appStore, ACHIEVEMENTS, computeXP } from '@/lib/appStore';
import { useAppState } from '@/lib/useAppState';

interface UnitSummary {
  unitNum: number;
  unitSlug: string;
  unitTitle: string;
  lessons: Array<{ slug: string; title: string; exerciseId: string }>;
}

interface SavedProject {
  id: string;
  name: string;
  files: Record<string, string>;
  updatedAt: number;
}

function formatDate(unixSec?: number): string {
  if (!unixSec) return '—';
  try {
    return new Date(unixSec * 1000).toLocaleDateString(undefined, {
      year: 'numeric',
      month: 'short',
      day: 'numeric',
    });
  } catch {
    return '—';
  }
}

export default function AccountDashboard({ units }: { units: UnitSummary[] }) {
  const state = useAppState();
  const [projects, setProjects] = useState<SavedProject[]>([]);
  const [projLoading, setProjLoading] = useState(false);

  // Profile form
  const [usernameInput, setUsernameInput] = useState('');
  const [profileBusy, setProfileBusy] = useState(false);
  const [profileMsg, setProfileMsg] = useState<{ kind: 'ok' | 'err'; text: string } | null>(null);

  // Password form
  const [curPw, setCurPw] = useState('');
  const [newPw, setNewPw] = useState('');
  const [pwBusy, setPwBusy] = useState(false);
  const [pwMsg, setPwMsg] = useState<{ kind: 'ok' | 'err'; text: string } | null>(null);

  // Sessions
  const [sessionBusy, setSessionBusy] = useState(false);

  // Danger zone
  const [dangerOpen, setDangerOpen] = useState(false);
  const [deleteConfirm, setDeleteConfirm] = useState('');
  const [deleteBusy, setDeleteBusy] = useState(false);
  const [deleteErr, setDeleteErr] = useState('');

  useEffect(() => {
    if (state.user) {
      setUsernameInput(state.user.username);
    }
  }, [state.user?.username]);

  useEffect(() => {
    if (!state.user) {
      setProjects([]);
      return;
    }
    setProjLoading(true);
    fetch('/api/projects', { credentials: 'same-origin' })
      .then((r) => (r.ok ? r.json() : null))
      .then((d) => {
        if (Array.isArray(d?.projects)) setProjects(d.projects);
      })
      .catch(() => {})
      .finally(() => setProjLoading(false));
  }, [state.user?.id]);

  if (!state.authReady) {
    return (
      <div className="mx-auto max-w-[1240px] px-4 sm:px-6 py-12">
        <div className="rounded-[var(--radius-lg)] border p-8 animate-pulse" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          <div className="h-6 w-48 rounded mb-3" style={{ background: 'var(--raised)' }} />
          <div className="h-4 w-72 rounded" style={{ background: 'var(--raised)' }} />
        </div>
      </div>
    );
  }

  if (!state.user) {
    return (
      <div className="mx-auto max-w-[540px] px-4 sm:px-6 py-20">
        <div
          className="rounded-[var(--radius-lg)] border p-8 text-center"
          style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
        >
          <img
            src="/images/hphp-mascot.png"
            alt="HolyPHP Elephpant"
            className="hphp-mark w-28 h-auto mx-auto mb-5 object-contain"
          />
          <h1 className="text-2xl font-bold tracking-tight m-0">Your HolyPHP Account</h1>
          <p className="text-sm mt-2 mb-6 leading-relaxed" style={{ color: 'var(--secondary)' }}>
            Sign in to sync course progress across devices, save multi-file Playground projects, unlock achievements, and run code on the online compiler.
          </p>
          <div className="flex flex-col gap-2.5 max-w-xs mx-auto">
            <button
              type="button"
              onClick={() => appStore.startGithubLogin('/account/')}
              disabled={!state.githubEnabled}
              className="inline-flex items-center justify-center gap-2 h-10 px-4 rounded-[var(--radius-sm)] border text-sm font-medium cursor-pointer disabled:opacity-50"
              style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
            >
              <Github size={16} />
              Continue with GitHub
            </button>
            <div className="grid grid-cols-2 gap-2.5">
              <button
                type="button"
                onClick={() => appStore.openAuth('login', 'Sign in to view your account overview.')}
                className="h-10 px-4 rounded-[var(--radius-sm)] text-sm font-semibold cursor-pointer"
                style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
              >
                Log in
              </button>
              <button
                type="button"
                onClick={() => appStore.openAuth('register', 'Create an account to save progress and projects.')}
                className="h-10 px-4 rounded-[var(--radius-sm)] border text-sm font-medium cursor-pointer"
                style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
              >
                Register
              </button>
            </div>
          </div>
        </div>
      </div>
    );
  }

  const user = state.user;
  const doneSet = new Set(state.progress.exercises);
  const totalLessons = units.reduce((n, u) => n + u.lessons.length, 0);
  const completedTotal = units.reduce((n, u) => n + u.lessons.filter((l) => doneSet.has(l.exerciseId)).length, 0);
  const xp = computeXP(state.progress);
  const quizEntries = Object.values(state.progress.quizzes);
  const quizzesPassed = quizEntries.length;
  const firstTryCount = quizEntries.filter((q) => q.firstTry).length;
  const unlockedCount = Object.keys(state.progress.achievements).length;

  async function saveUsername(e: React.FormEvent) {
    e.preventDefault();
    setProfileMsg(null);
    const trimmed = usernameInput.trim();
    if (!/^[A-Za-z0-9_-]{3,24}$/.test(trimmed)) {
      setProfileMsg({ kind: 'err', text: '3–24 characters (letters, numbers, _ or -).' });
      return;
    }
    setProfileBusy(true);
    try {
      const res = await fetch('/api/auth/profile', {
        method: 'POST',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ username: trimmed }),
      });
      const data = await res.json().catch(() => ({}));
      if (!res.ok || !data.success || !data.user) {
        setProfileMsg({ kind: 'err', text: data.error || 'Could not update username.' });
        return;
      }
      appStore.updateUser(data.user);
      setProfileMsg({ kind: 'ok', text: 'Username updated.' });
      appStore.toast('Profile updated', `Now known as @${data.user.username}`);
    } catch {
      setProfileMsg({ kind: 'err', text: 'Network error while updating username.' });
    } finally {
      setProfileBusy(false);
    }
  }

  async function savePassword(e: React.FormEvent) {
    e.preventDefault();
    setPwMsg(null);
    if (newPw.length < 8) {
      setPwMsg({ kind: 'err', text: 'New password must be at least 8 characters.' });
      return;
    }
    setPwBusy(true);
    try {
      const res = await fetch('/api/auth/password', {
        method: 'POST',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          currentPassword: user.hasPassword ? curPw : undefined,
          newPassword: newPw,
        }),
      });
      const data = await res.json().catch(() => ({}));
      if (!res.ok || !data.success) {
        setPwMsg({ kind: 'err', text: data.error || 'Could not update password.' });
        return;
      }
      if (data.user) appStore.updateUser(data.user);
      setCurPw('');
      setNewPw('');
      setPwMsg({ kind: 'ok', text: user.hasPassword ? 'Password changed.' : 'Password set.' });
      appStore.toast('Security updated', 'Your password has been saved.');
    } catch {
      setPwMsg({ kind: 'err', text: 'Network error while updating password.' });
    } finally {
      setPwBusy(false);
    }
  }

  async function revokeOtherSessions() {
    setSessionBusy(true);
    try {
      const res = await fetch('/api/auth/sessions/revoke', {
        method: 'POST',
        credentials: 'same-origin',
      });
      const data = await res.json().catch(() => ({}));
      if (res.ok && data.success) {
        appStore.updateUser({ ...user, sessionCount: 1 });
        appStore.toast('Sessions revoked', `${data.revoked ?? 0} other session(s) signed out.`, 'info');
      } else {
        appStore.toast('Failed', data.error || 'Could not revoke sessions.', 'error');
      }
    } catch {
      appStore.toast('Failed', 'Could not reach server.', 'error');
    } finally {
      setSessionBusy(false);
    }
  }

  async function deleteProject(id: string, name: string) {
    if (!window.confirm(`Delete saved project "${name}"?`)) return;
    try {
      const res = await fetch(`/api/projects?id=${encodeURIComponent(id)}`, {
        method: 'DELETE',
        credentials: 'same-origin',
      });
      if (res.ok) {
        setProjects((prev) => prev.filter((p) => p.id !== id));
        appStore.toast('Project deleted', name, 'info');
      }
    } catch {
      appStore.toast('Failed', 'Could not delete project.', 'error');
    }
  }

  function exportData() {
    const payload = {
      exportedAt: new Date().toISOString(),
      user: {
        id: user.id,
        username: user.username,
        email: user.email,
        hasGithub: Boolean(user.hasGithub),
        createdAt: user.createdAt,
      },
      progress: state.progress,
      xp,
      projects,
    };
    const blob = new Blob([JSON.stringify(payload, null, 2)], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `holyphp-account-${user.username}.json`;
    a.click();
    URL.revokeObjectURL(url);
  }

  async function deleteAccount(e: React.FormEvent) {
    e.preventDefault();
    setDeleteErr('');
    if (deleteConfirm.trim() !== user.username) {
      setDeleteErr('Please type your exact username to confirm deletion.');
      return;
    }
    setDeleteBusy(true);
    try {
      const res = await fetch('/api/auth/account', {
        method: 'DELETE',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ confirm: deleteConfirm.trim() }),
      });
      const data = await res.json().catch(() => ({}));
      if (!res.ok || !data.success) {
        setDeleteErr(data.error || 'Could not delete account.');
        return;
      }
      appStore.clearSessionLocal();
      appStore.toast('Account deleted', 'Your account and saved data have been removed.', 'info');
    } catch {
      setDeleteErr('Network error while deleting account.');
    } finally {
      setDeleteBusy(false);
    }
  }

  return (
    <div className="mx-auto max-w-[1240px] px-4 sm:px-6 py-10 space-y-6">
      {/* Profile Header */}
      <section
        className="rounded-[var(--radius-lg)] border p-6 flex flex-col md:flex-row md:items-center md:justify-between gap-6"
        style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}
      >
        <div className="flex items-center gap-4 min-w-0">
          {user.avatarUrl ? (
            <img
              src={user.avatarUrl}
              alt={user.username}
              className="w-14 h-14 rounded-full object-cover border shrink-0"
              style={{ borderColor: 'var(--border-high)' }}
            />
          ) : (
            <div
              className="w-14 h-14 rounded-full flex items-center justify-center font-code text-lg font-bold uppercase border shrink-0"
              style={{ background: 'var(--accent-soft)', borderColor: 'color-mix(in srgb, var(--accent) 45%, var(--border))', color: 'var(--accent)' }}
            >
              {user.username.slice(0, 2)}
            </div>
          )}
          <div className="min-w-0">
            <h1 className="text-2xl font-bold tracking-tight m-0 truncate">@{user.username}</h1>
            <div className="text-xs mt-0.5 truncate" style={{ color: 'var(--muted)' }}>
              {user.email} · Member since {formatDate(user.createdAt)}
            </div>
            <div className="flex flex-wrap items-center gap-2 mt-2.5">
              {user.hasGithub ? (
                <span
                  className="inline-flex items-center gap-1.5 px-2.5 py-0.5 rounded-full text-[11px] font-medium border"
                  style={{ background: 'var(--accent-soft)', borderColor: 'color-mix(in srgb, var(--accent) 40%, var(--border))', color: 'var(--accent)' }}
                >
                  <Github size={12} /> GitHub connected
                </span>
              ) : (
                state.githubEnabled && (
                  <button
                    type="button"
                    onClick={() => appStore.startGithubLogin('/account/')}
                    className="inline-flex items-center gap-1.5 px-2.5 py-0.5 rounded-full text-[11px] font-medium border cursor-pointer hover:border-[var(--border-high)]"
                    style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
                  >
                    <Github size={12} /> Connect GitHub
                  </button>
                )
              )}
              <span
                className="inline-flex items-center gap-1.5 px-2.5 py-0.5 rounded-full text-[11px] font-medium border"
                style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--secondary)' }}
              >
                <KeyRound size={12} /> {user.hasPassword ? 'Password set' : 'GitHub-only'}
              </span>
            </div>
          </div>
        </div>

        <div className="flex items-center gap-4 shrink-0">
          <img
            src="/images/hphp-mascot.png"
            alt="HolyPHP Elephpant"
            className="hphp-mark hidden md:block w-20 h-auto object-contain"
          />
          <div className="flex flex-wrap gap-2">
            <a
              href="/learn/"
              className="inline-flex items-center gap-1.5 h-9 px-3.5 rounded-[var(--radius-sm)] text-xs font-semibold no-underline"
              style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
            >
              Continue learning <ArrowRight size={13} />
            </a>
            <a
              href="/playground/"
              className="inline-flex items-center gap-1.5 h-9 px-3.5 rounded-[var(--radius-sm)] border text-xs font-medium no-underline"
              style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
            >
              <Terminal size={13} /> Playground
            </a>
            <button
              type="button"
              onClick={() => appStore.logout()}
              className="inline-flex items-center gap-1.5 h-9 px-3.5 rounded-[var(--radius-sm)] border text-xs font-medium cursor-pointer"
              style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--error)' }}
            >
              <LogOut size={13} /> Sign out
            </button>
          </div>
        </div>
      </section>

      {/* 4-Column Stats */}
      <section className="grid grid-cols-2 lg:grid-cols-4 gap-4">
        <div className="rounded-[var(--radius-md)] border p-4" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          <div className="text-xs" style={{ color: 'var(--muted)' }}>Total XP</div>
          <div className="font-code text-2xl font-bold tabular-nums mt-1" style={{ color: 'var(--accent)' }}>{xp}</div>
          <div className="text-[11px] mt-0.5" style={{ color: 'var(--muted)' }}>{unlockedCount}/12 badges unlocked</div>
        </div>
        <div className="rounded-[var(--radius-md)] border p-4" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          <div className="text-xs" style={{ color: 'var(--muted)' }}>Lessons completed</div>
          <div className="font-code text-2xl font-bold tabular-nums mt-1">{completedTotal} / {totalLessons}</div>
          <div className="text-[11px] mt-0.5" style={{ color: 'var(--muted)' }}>{totalLessons ? Math.round((completedTotal / totalLessons) * 100) : 0}% of course</div>
        </div>
        <div className="rounded-[var(--radius-md)] border p-4" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          <div className="text-xs" style={{ color: 'var(--muted)' }}>Quizzes passed</div>
          <div className="font-code text-2xl font-bold tabular-nums mt-1">{quizzesPassed}</div>
          <div className="text-[11px] mt-0.5" style={{ color: 'var(--muted)' }}>{firstTryCount} on first try</div>
        </div>
        <div className="rounded-[var(--radius-md)] border p-4" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
          <div className="text-xs" style={{ color: 'var(--muted)' }}>Saved projects</div>
          <div className="font-code text-2xl font-bold tabular-nums mt-1">{projects.length} / 20</div>
          <div className="text-[11px] mt-0.5" style={{ color: 'var(--muted)' }}>Synced in Playground</div>
        </div>
      </section>

      {/* Main 2-Column Body */}
      <div className="grid lg:grid-cols-12 gap-6 items-start">
        {/* Left column (7) */}
        <div className="lg:col-span-7 space-y-6">
          {/* Course Progress */}
          <section className="rounded-[var(--radius-lg)] border p-6" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="flex items-center justify-between gap-2 mb-4">
              <h2 className="text-lg font-semibold m-0">Course progress</h2>
              <a href="/learn/" className="text-xs no-underline hover:underline" style={{ color: 'var(--cyan)' }}>View all units →</a>
            </div>
            <div className="space-y-3">
              {units.map((u) => {
                const done = u.lessons.filter((l) => doneSet.has(l.exerciseId)).length;
                const total = u.lessons.length;
                const pct = total ? Math.round((done / total) * 100) : 0;
                const nextLesson = u.lessons.find((l) => !doneSet.has(l.exerciseId)) || u.lessons[0];
                return (
                  <div key={u.unitSlug} className="rounded-[var(--radius-md)] border p-3.5" style={{ background: 'var(--bg)', borderColor: 'var(--border)' }}>
                    <div className="flex items-center justify-between gap-3 mb-2">
                      <div className="flex items-center gap-2 min-w-0">
                        <span className="font-code text-xs" style={{ color: done === total && total > 0 ? 'var(--accent)' : 'var(--muted)' }}>
                          {String(u.unitNum).padStart(2, '0')}
                        </span>
                        <span className="text-sm font-medium truncate">{u.unitTitle}</span>
                      </div>
                      <div className="flex items-center gap-3 shrink-0">
                        <span className="font-code text-xs tabular-nums" style={{ color: 'var(--muted)' }}>{done}/{total}</span>
                        {nextLesson && (
                          <a
                            href={`/learn/${u.unitSlug}/${nextLesson.slug}/`}
                            className="text-xs font-medium no-underline hover:underline"
                            style={{ color: 'var(--accent)' }}
                          >
                            {done === 0 ? 'Start' : done === total ? 'Review' : 'Continue'}
                          </a>
                        )}
                      </div>
                    </div>
                    <div className="h-1.5 rounded-full overflow-hidden" style={{ background: 'var(--raised)' }}>
                      <div
                        className="h-full rounded-full transition-all"
                        style={{ width: `${pct}%`, background: 'var(--accent)' }}
                      />
                    </div>
                  </div>
                );
              })}
            </div>
          </section>

          {/* Saved Projects */}
          <section className="rounded-[var(--radius-lg)] border p-6" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="flex items-center justify-between gap-2 mb-4">
              <h2 className="text-lg font-semibold m-0 flex items-center gap-2">
                <FolderCode size={18} style={{ color: 'var(--cyan)' }} /> Saved Playground projects
              </h2>
              <a href="/playground/" className="text-xs no-underline hover:underline" style={{ color: 'var(--cyan)' }}>Open IDE →</a>
            </div>
            {projLoading ? (
              <p className="text-xs m-0" style={{ color: 'var(--muted)' }}>Loading projects…</p>
            ) : projects.length === 0 ? (
              <div className="rounded-[var(--radius-md)] border p-6 text-center" style={{ background: 'var(--bg)', borderColor: 'var(--border)' }}>
                <img src="/images/hphp-mascot.png" alt="HolyPHP Elephpant" className="hphp-mark w-20 h-auto mx-auto mb-3 object-contain opacity-90" />
                <div className="text-sm font-medium mb-1">No saved projects yet</div>
                <p className="text-xs m-0 mb-4" style={{ color: 'var(--muted)' }}>
                  Save multi-file scripts in the Playground to keep them synced here.
                </p>
                <a
                  href="/playground/"
                  className="inline-flex items-center gap-1.5 h-9 px-3.5 rounded-[var(--radius-sm)] text-xs font-semibold no-underline"
                  style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
                >
                  <Terminal size={13} /> Open Playground
                </a>
              </div>
            ) : (
              <div className="space-y-2.5">
                {projects.map((p) => {
                  const fileNames = Object.keys(p.files || {});
                  return (
                    <div
                      key={p.id}
                      className="rounded-[var(--radius-md)] border px-4 py-3 flex flex-wrap items-center justify-between gap-3"
                      style={{ background: 'var(--bg)', borderColor: 'var(--border)' }}
                    >
                      <div className="min-w-0">
                        <div className="text-sm font-semibold truncate">{p.name}</div>
                        <div className="text-[11px] font-code mt-0.5 truncate" style={{ color: 'var(--muted)' }}>
                          {fileNames.length} file{fileNames.length === 1 ? '' : 's'} ({fileNames.slice(0, 3).join(', ')}{fileNames.length > 3 ? '…' : ''}) · Updated {formatDate(p.updatedAt)}
                        </div>
                      </div>
                      <div className="flex items-center gap-2 shrink-0">
                        <a
                          href={`/playground/?project=${encodeURIComponent(p.id)}`}
                          className="inline-flex items-center gap-1 h-8 px-3 rounded-[var(--radius-sm)] border text-xs font-medium no-underline"
                          style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--accent)' }}
                        >
                          Open
                        </a>
                        <button
                          type="button"
                          onClick={() => deleteProject(p.id, p.name)}
                          className="inline-flex items-center justify-center w-8 h-8 rounded-[var(--radius-sm)] border cursor-pointer"
                          style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--error)' }}
                          aria-label={`Delete ${p.name}`}
                          title="Delete project"
                        >
                          <Trash2 size={13} />
                        </button>
                      </div>
                    </div>
                  );
                })}
              </div>
            )}
          </section>
        </div>

        {/* Right column (5) */}
        <div className="lg:col-span-5 space-y-6">
          {/* Achievements */}
          <section className="rounded-[var(--radius-lg)] border p-6" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="flex items-center justify-between gap-2 mb-4">
              <h2 className="text-lg font-semibold m-0 flex items-center gap-2">
                <Trophy size={17} style={{ color: 'var(--accent)' }} /> Achievements
              </h2>
              <span className="font-code text-xs tabular-nums" style={{ color: 'var(--muted)' }}>{unlockedCount}/12</span>
            </div>
            <div className="grid grid-cols-2 gap-2.5">
              {ACHIEVEMENTS.map((a) => {
                const date = state.progress.achievements[a.id];
                return (
                  <div
                    key={a.id}
                    className="rounded-[var(--radius-md)] border p-2.5"
                    style={{
                      background: date ? 'var(--accent-soft)' : 'var(--bg)',
                      borderColor: date ? 'color-mix(in srgb, var(--accent) 45%, var(--border))' : 'var(--border)',
                    }}
                  >
                    <div className="flex items-center justify-between mb-1">
                      <Sparkles size={12} style={{ color: date ? 'var(--accent)' : 'var(--muted)' }} />
                      {date && <Check size={12} style={{ color: 'var(--accent)' }} />}
                    </div>
                    <div className="text-xs font-semibold truncate">{a.title}</div>
                    <div className="text-[10px] mt-0.5 leading-snug" style={{ color: 'var(--muted)' }}>
                      {date || a.desc}
                    </div>
                  </div>
                );
              })}
            </div>
          </section>

          {/* Account & Security */}
          <section className="rounded-[var(--radius-lg)] border p-6 space-y-5" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <h2 className="text-lg font-semibold m-0 flex items-center gap-2">
              <Shield size={17} style={{ color: 'var(--cyan)' }} /> Account &amp; security
            </h2>

            {/* Change username */}
            <form onSubmit={saveUsername} className="space-y-2 pb-5 border-b" style={{ borderColor: 'var(--border)' }}>
              <label className="text-xs font-medium flex items-center gap-1.5" style={{ color: 'var(--secondary)' }}>
                <UserIcon size={12} /> Username
              </label>
              <div className="flex gap-2">
                <input
                  value={usernameInput}
                  onChange={(e) => setUsernameInput(e.target.value)}
                  className="flex-1 min-w-0 h-9 px-3 rounded-[var(--radius-sm)] border text-xs outline-none"
                  style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
                />
                <button
                  type="submit"
                  disabled={profileBusy}
                  className="h-9 px-3.5 rounded-[var(--radius-sm)] text-xs font-semibold cursor-pointer disabled:opacity-60 shrink-0"
                  style={{ background: 'var(--raised)', border: '1px solid var(--border)', color: 'var(--text)' }}
                >
                  {profileBusy ? 'Saving…' : 'Save'}
                </button>
              </div>
              {profileMsg && (
                <div className="text-[11px]" style={{ color: profileMsg.kind === 'ok' ? 'var(--accent)' : 'var(--error)' }}>
                  {profileMsg.text}
                </div>
              )}
            </form>

            {/* Change / set password */}
            <form onSubmit={savePassword} className="space-y-2.5 pb-5 border-b" style={{ borderColor: 'var(--border)' }}>
              <label className="text-xs font-medium flex items-center gap-1.5" style={{ color: 'var(--secondary)' }}>
                <KeyRound size={12} /> {user.hasPassword ? 'Change password' : 'Set a password (optional)'}
              </label>
              {user.hasPassword && (
                <input
                  type="password"
                  value={curPw}
                  onChange={(e) => setCurPw(e.target.value)}
                  placeholder="Current password"
                  required
                  className="w-full h-9 px-3 rounded-[var(--radius-sm)] border text-xs outline-none"
                  style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
                />
              )}
              <input
                type="password"
                value={newPw}
                onChange={(e) => setNewPw(e.target.value)}
                placeholder="New password (min. 8 characters)"
                required
                className="w-full h-9 px-3 rounded-[var(--radius-sm)] border text-xs outline-none"
                style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
              />
              <button
                type="submit"
                disabled={pwBusy}
                className="h-9 px-3.5 rounded-[var(--radius-sm)] border text-xs font-semibold cursor-pointer disabled:opacity-60"
                style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
              >
                {pwBusy ? 'Saving…' : user.hasPassword ? 'Update password' : 'Set password'}
              </button>
              {pwMsg && (
                <div className="text-[11px]" style={{ color: pwMsg.kind === 'ok' ? 'var(--accent)' : 'var(--error)' }}>
                  {pwMsg.text}
                </div>
              )}
            </form>

            {/* Sessions & Data */}
            <div className="space-y-2.5 pb-5 border-b" style={{ borderColor: 'var(--border)' }}>
              <div className="text-xs" style={{ color: 'var(--secondary)' }}>
                Active sessions: <span className="font-code font-semibold" style={{ color: 'var(--text)' }}>{user.sessionCount ?? 1}</span>
              </div>
              <div className="flex flex-wrap gap-2">
                <button
                  type="button"
                  onClick={revokeOtherSessions}
                  disabled={sessionBusy}
                  className="h-8 px-3 rounded-[var(--radius-sm)] border text-xs cursor-pointer disabled:opacity-60"
                  style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
                >
                  Sign out other devices
                </button>
                <button
                  type="button"
                  onClick={exportData}
                  className="inline-flex items-center gap-1.5 h-8 px-3 rounded-[var(--radius-sm)] border text-xs cursor-pointer"
                  style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--cyan)' }}
                >
                  <Download size={12} /> Export my data (JSON)
                </button>
              </div>
            </div>

            {/* Danger Zone */}
            <div>
              <button
                type="button"
                onClick={() => setDangerOpen((v) => !v)}
                className="text-xs font-medium cursor-pointer hover:underline"
                style={{ color: 'var(--error)' }}
              >
                {dangerOpen ? 'Hide danger zone' : 'Delete account…'}
              </button>
              {dangerOpen && (
                <form
                  onSubmit={deleteAccount}
                  className="mt-3 rounded-[var(--radius-md)] border p-3.5 space-y-2.5"
                  style={{ borderColor: 'color-mix(in srgb, var(--error) 40%, var(--border))', background: 'color-mix(in srgb, var(--error) 6%, transparent)' }}
                >
                  <p className="text-[11px] m-0 leading-relaxed" style={{ color: 'var(--secondary)' }}>
                    Permanently deletes your profile, progress, achievements, and saved projects. Type <code className="font-code">{user.username}</code> to confirm.
                  </p>
                  <input
                    value={deleteConfirm}
                    onChange={(e) => setDeleteConfirm(e.target.value)}
                    placeholder={user.username}
                    className="w-full h-9 px-3 rounded-[var(--radius-sm)] border text-xs outline-none"
                    style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
                  />
                  {deleteErr && <div className="text-[11px]" style={{ color: 'var(--error)' }}>{deleteErr}</div>}
                  <button
                    type="submit"
                    disabled={deleteBusy}
                    className="h-8 px-3 rounded-[var(--radius-sm)] text-xs font-semibold cursor-pointer disabled:opacity-60"
                    style={{ background: 'var(--error)', color: '#fff' }}
                  >
                    {deleteBusy ? 'Deleting…' : 'Permanently delete account'}
                  </button>
                </form>
              )}
            </div>
          </section>
        </div>
      </div>
    </div>
  );
}
