export interface User {
  id: number;
  username: string;
  email: string;
  avatarUrl?: string | null;
  hasGithub?: boolean;
  hasPassword?: boolean;
  sessionCount?: number;
  createdAt?: number;
}

export interface ProgressState {
  chapters: number[];
  exercises: string[];
  quizzes: Record<string, { passed: boolean; firstTry: boolean }>;
  compiledOnce: boolean;
  achievements: Record<string, string>;
}

export interface AchievementDef {
  id: string;
  title: string;
  desc: string;
}

export const ACHIEVEMENTS: AchievementDef[] = [
  { id: 'first_steps',       title: 'First Steps',       desc: 'Complete your first lesson' },
  { id: 'type_checked',      title: 'Type Checked',      desc: 'Finish Unit 02 (Types & Decisions)' },
  { id: 'in_control',        title: 'In Control',        desc: 'Build the Score & Grade Analyzer mini-app' },
  { id: 'function_author',   title: 'Function Author',   desc: 'Finish Unit 03 (Functions & Organization)' },
  { id: 'ownership',         title: 'Ownership',         desc: 'Complete the single ownership lesson' },
  { id: 'borrow_checker',    title: 'Borrow Checker',    desc: 'Solve a borrowing exercise' },
  { id: 'data_modeler',      title: 'Data Modeler',      desc: 'Finish Unit 04 (Lists, Maps & Classes)' },
  { id: 'package_explorer',  title: 'Package Explorer',  desc: 'Complete a package exercise' },
  { id: 'debugger',          title: 'Debugger',          desc: 'Compile code on the online compiler' },
  { id: 'quiz_master',       title: 'Quiz Master',       desc: 'Answer a quiz right on the first try' },
  { id: 'independent_study', title: 'Independent Study', desc: 'Complete 10 exercises' },
  { id: 'course_complete',   title: 'Course Complete',   desc: 'Complete all 24 lessons' },
];

const STORAGE_KEY = 'hphp-learn-v3';

export interface ToastItem {
  id: string;
  title: string;
  subtitle?: string;
  kind?: 'mint' | 'info' | 'error';
}

export interface AppSnapshot {
  user: User | null;
  authReady: boolean;
  githubEnabled: boolean;
  progress: ProgressState;
  theme: 'dark' | 'light';
  authOpen: boolean;
  authMode: 'login' | 'register';
  authReason: string;
  drawerOpen: boolean;
  paletteOpen: boolean;
  toasts: ToastItem[];
}

function emptyProgress(): ProgressState {
  return { chapters: [], exercises: [], quizzes: {}, compiledOnce: false, achievements: {} };
}

function normalizeProgress(raw: unknown): ProgressState {
  const out = emptyProgress();
  if (!raw || typeof raw !== 'object') return out;
  const r = raw as Record<string, unknown>;
  if (Array.isArray(r.chapters)) {
    out.chapters = [...new Set(r.chapters.map(Number).filter((n) => n >= 1 && n <= 24))].sort((a, b) => a - b);
  }
  if (Array.isArray(r.exercises)) {
    out.exercises = [...new Set(r.exercises.map(String))];
  }
  if (r.quizzes && typeof r.quizzes === 'object') {
    for (const [k, v] of Object.entries(r.quizzes as Record<string, any>)) {
      if (v && typeof v === 'object' && v.passed) {
        out.quizzes[k] = { passed: true, firstTry: Boolean(v.firstTry) };
      }
    }
  }
  out.compiledOnce = Boolean(r.compiledOnce);
  if (r.achievements && typeof r.achievements === 'object') {
    for (const [k, v] of Object.entries(r.achievements as Record<string, unknown>)) {
      if (typeof v === 'string') out.achievements[k] = v;
    }
  }
  return out;
}

function mergeProgress(a: ProgressState, b: ProgressState): ProgressState {
  const quizzes: ProgressState['quizzes'] = { ...a.quizzes };
  for (const [k, v] of Object.entries(b.quizzes)) {
    quizzes[k] = { passed: true, firstTry: Boolean(quizzes[k]?.firstTry || v.firstTry) };
  }
  return {
    chapters: [...new Set([...a.chapters, ...b.chapters])].sort((x, y) => x - y),
    exercises: [...new Set([...a.exercises, ...b.exercises])],
    quizzes,
    compiledOnce: a.compiledOnce || b.compiledOnce,
    achievements: { ...a.achievements, ...b.achievements },
  };
}

export function computeXP(p: ProgressState): number {
  return p.exercises.length * 20 + Object.keys(p.quizzes).length * 10 + (p.compiledOnce ? 15 : 0);
}

class AppStore {
  private state: AppSnapshot = {
    user: null,
    authReady: false,
    githubEnabled: true,
    progress: emptyProgress(),
    theme: 'dark',
    authOpen: false,
    authMode: 'login',
    authReason: '',
    drawerOpen: false,
    paletteOpen: false,
    toasts: [],
  };
  private listeners = new Set<() => void>();
  private pendingAuthCb: ((u: User) => void) | null = null;
  private initialized = false;

  getSnapshot = (): AppSnapshot => this.state;

  subscribe = (fn: () => void) => {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  };

  private set(patch: Partial<AppSnapshot>) {
    this.state = { ...this.state, ...patch };
    this.listeners.forEach((l) => l());
  }

  init() {
    if (this.initialized || typeof window === 'undefined') return;
    this.initialized = true;
    let progress = emptyProgress();
    try {
      progress = normalizeProgress(JSON.parse(localStorage.getItem(STORAGE_KEY) || 'null'));
    } catch {}
    const savedTheme = document.documentElement.dataset.theme === 'light' ? 'light' : 'dark';
    this.set({ progress, theme: savedTheme });
    this.checkSession();
  }

  toast(title: string, subtitle?: string, kind: ToastItem['kind'] = 'mint') {
    const id = 't_' + Math.random().toString(36).slice(2, 9);
    this.set({ toasts: [...this.state.toasts, { id, title, subtitle, kind }] });
    setTimeout(() => {
      this.set({ toasts: this.state.toasts.filter((t) => t.id !== id) });
    }, 3600);
  }

  toggleTheme() {
    const next = this.state.theme === 'dark' ? 'light' : 'dark';
    document.documentElement.dataset.theme = next;
    try { localStorage.setItem('hphp-theme-v2', next); } catch {}
    this.set({ theme: next });
  }

  setPaletteOpen(open: boolean) { this.set({ paletteOpen: open }); }
  setDrawerOpen(open: boolean) { this.set({ drawerOpen: open }); }

  openAuth(mode: 'login' | 'register' = 'login', reason = '', cb?: (u: User) => void) {
    this.pendingAuthCb = cb || null;
    this.set({
      authOpen: true,
      authMode: mode,
      authReason: reason || (mode === 'register' ? 'Create an account to sync progress and run code on the server compiler.' : 'Sign in to sync progress and execute code in the sandbox.'),
    });
  }

  closeAuth() {
    this.pendingAuthCb = null;
    this.set({ authOpen: false });
  }

  requireAuth(reason: string, cb: (u: User) => void): boolean {
    if (this.state.user) {
      cb(this.state.user);
      return true;
    }
    this.openAuth('login', reason, cb);
    return false;
  }

  startGithubLogin(nextPath?: string) {
    if (typeof window === 'undefined') return;
    const next = nextPath || (window.location.pathname + window.location.search);
    window.location.href = '/api/auth/github?next=' + encodeURIComponent(next);
  }

  async checkSession() {
    let authOk: string | null = null;
    let authError: string | null = null;
    if (typeof window !== 'undefined') {
      const url = new URL(window.location.href);
      authOk = url.searchParams.get('auth_ok');
      authError = url.searchParams.get('auth_error');
      if (authOk || authError) {
        url.searchParams.delete('auth_ok');
        url.searchParams.delete('auth_error');
        const cleanUrl = url.pathname + (url.search ? url.search : '') + url.hash;
        window.history.replaceState({}, '', cleanUrl);
      }
    }
    const errMessages: Record<string, string> = {
      github_not_configured: 'GitHub OAuth is not configured on this server yet.',
      github_denied: 'GitHub sign-in was cancelled.',
      github_state: 'GitHub sign-in expired or failed verification. Please try again.',
      github_token: 'Could not exchange the GitHub authorization code.',
      github_profile: 'Could not load your GitHub profile.',
      github_already_linked: 'This GitHub account is already linked to another HolyPHP account.',
    };
    if (authError) {
      this.toast('GitHub sign-in failed', errMessages[authError] || 'Please try again.', 'error');
    }
    try {
      const res = await fetch('/api/auth/me', { credentials: 'same-origin' });
      if (!res.ok) { this.set({ authReady: true }); return; }
      const data = await res.json();
      const githubEnabled = Boolean(data?.providers?.github ?? true);
      if (data?.authenticated && data.user) {
        const merged = mergeProgress(this.state.progress, normalizeProgress(data.progress));
        this.saveLocal(merged);
        this.set({ user: data.user, progress: merged, authReady: true, githubEnabled });
        if (authOk === 'github') {
          await this.syncProgress(merged);
          this.toast('Signed in with GitHub', `Welcome, ${data.user.username}`);
        } else if (authOk === 'github_linked') {
          this.toast('GitHub connected', 'Your GitHub account is now linked.');
        }
      } else {
        this.set({ user: null, authReady: true, githubEnabled });
      }
    } catch {
      this.set({ authReady: true });
    }
  }

  async completeAuth(user: User, serverProgress: unknown) {
    const merged = mergeProgress(this.state.progress, normalizeProgress(serverProgress));
    this.evaluateAchievements(merged, true);
    this.saveLocal(merged);
    const cb = this.pendingAuthCb;
    this.pendingAuthCb = null;
    this.set({ user, progress: merged, authOpen: false });
    await this.syncProgress(merged);
    this.toast(`Signed in as ${user.username}`, 'Progress synced with your account.');
    if (cb) cb(user);
  }

  async logout() {
    try { await fetch('/api/auth/logout', { method: 'POST', credentials: 'same-origin' }); } catch {}
    this.set({ user: null });
    this.toast('Signed out', 'Local course progress remains on this device.', 'info');
  }

  updateUser(user: User) {
    this.set({ user });
  }

  clearSessionLocal() {
    this.set({ user: null });
  }

  private saveLocal(p: ProgressState) {
    try { localStorage.setItem(STORAGE_KEY, JSON.stringify(p)); } catch {}
  }

  private async syncProgress(p: ProgressState) {
    this.saveLocal(p);
    if (!this.state.user) return;
    try {
      const res = await fetch('/api/progress', {
        method: 'POST',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(p),
      });
      if (res.ok) {
        const data = await res.json();
        if (data?.progress) {
          const merged = mergeProgress(p, normalizeProgress(data.progress));
          this.saveLocal(merged);
          this.set({ progress: merged });
        }
      }
    } catch {}
  }

  private evaluateAchievements(p: ProgressState, silent = false) {
    const ex = new Set(p.exercises);
    const qs = Object.values(p.quizzes);
    const today = new Date().toISOString().slice(0, 10);
    const hasPrefix = (pref: string) => p.exercises.some((id) => id.startsWith(pref));
    const countPrefix = (pref: string) => p.exercises.filter((id) => id.startsWith(pref)).length;

    const rules: Record<string, boolean> = {
      first_steps:       ex.size >= 1,
      type_checked:      countPrefix('u02-') >= 4,
      in_control:        ex.has('u02-l04'),
      function_author:   countPrefix('u03-') >= 4,
      ownership:         ex.has('u05-l01'),
      borrow_checker:    hasPrefix('u05-l02') || hasPrefix('u05-l03'),
      data_modeler:      countPrefix('u04-') >= 4,
      package_explorer:  hasPrefix('u06-'),
      debugger:          p.compiledOnce,
      quiz_master:       qs.some((q) => q.firstTry),
      independent_study: ex.size >= 10,
      course_complete:   ex.size >= 24,
    };

    for (const def of ACHIEVEMENTS) {
      if (rules[def.id] && !p.achievements[def.id]) {
        p.achievements[def.id] = today;
        if (!silent) this.toast(`Achievement unlocked: ${def.title}`, def.desc, 'mint');
      }
    }
  }

  markExerciseDone(id: string) {
    if (this.state.progress.exercises.includes(id)) return;
    const next: ProgressState = {
      ...this.state.progress,
      exercises: [...this.state.progress.exercises, id],
      achievements: { ...this.state.progress.achievements },
    };
    this.evaluateAchievements(next, false);
    this.set({ progress: next });
    this.syncProgress(next);
    this.toast('Lesson exercise passed', '+20 XP');
  }

  markQuizDone(id: string, firstTry: boolean) {
    const prev = this.state.progress.quizzes[id];
    if (prev && (prev.firstTry || !firstTry)) return;
    const next: ProgressState = {
      ...this.state.progress,
      quizzes: { ...this.state.progress.quizzes, [id]: { passed: true, firstTry: Boolean(prev?.firstTry || firstTry) } },
      achievements: { ...this.state.progress.achievements },
    };
    this.evaluateAchievements(next, false);
    this.set({ progress: next });
    this.syncProgress(next);
    if (!prev) this.toast('Quiz passed', '+10 XP');
  }

  markCompiled() {
    if (this.state.progress.compiledOnce) return;
    const next: ProgressState = {
      ...this.state.progress,
      compiledOnce: true,
      achievements: { ...this.state.progress.achievements },
    };
    this.evaluateAchievements(next, false);
    this.set({ progress: next });
    this.syncProgress(next);
  }
}

export const appStore = new AppStore();
