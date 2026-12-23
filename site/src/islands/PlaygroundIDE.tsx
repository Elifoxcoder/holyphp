import React, { useEffect, useRef, useState } from 'react';
import {
  Play, Square, Plus, Trash2, Save, FolderOpen, FileCode, Terminal,
  AlertCircle, Lock, Sparkles, ChevronRight, ChevronDown, PanelLeftClose, PanelLeft, Github,
} from 'lucide-react';
import type { Diagnostic } from '@codemirror/lint';
import CodeEditor from '@/editor/CodeEditor';
import { appStore } from '@/lib/appStore';
import { useAppState } from '@/lib/useAppState';
import { bridge } from '@/lib/bridge';

const DRAFT_KEY = 'hphp-ide-v3-draft';

const PRESETS: Record<string, { label: string; files: Record<string, string> }> = {
  hello: {
    label: 'Hello World',
    files: {
      'main.hphp': `function greet(string $name): string {\n    return "Hello, {$name}!";\n}\n\necho greet("HolyPHP") . "\\n";\n`,
    },
  },
  fib: {
    label: 'Fibonacci',
    files: {
      'main.hphp': `function fib(int $n): int {\n    if ($n < 2) { return $n; }\n    return fib($n - 1) + fib($n - 2);\n}\n\nfor ($i = 0; $i < 12; $i++) {\n    echo "fib({$i}) = " . fib($i) . "\\n";\n}\n`,
    },
  },
  classes: {
    label: 'Classes & Objects',
    files: {
      'main.hphp': `class Counter {\n    pub int $count = 0;\n    pub function bump(): void { $this->count += 1; }\n    pub function get(): int { return $this->count; }\n}\n\n$c = new Counter();\n$c->bump();\n$c->bump();\necho "Count: " . $c->get() . "\\n";\n`,
    },
  },
  multifile: {
    label: 'Multi-file Import',
    files: {
      'main.hphp': `import "helpers";\n\necho formatBanner("Multi-file") . "\\n";\necho "Square(9) = " . square(9) . "\\n";\n`,
      'helpers.hphp': `function square(int $n): int {\n    return $n * $n;\n}\n\nfunction formatBanner(string $title): string {\n    return "=== " . strtoupper($title) . " ===";\n}\n`,
    },
  },
  json: {
    label: 'JSON Output',
    files: {
      'main.hphp': `$data = ["language" => "HolyPHP", "version" => "2.4.0", "compiled" => true];\necho json_encode($data, JSON_PRETTY_PRINT) . "\\n";\n`,
    },
  },
  colors: {
    label: 'ANSI Colors',
    files: {
      'main.hphp': `println("Compiled cleanly", GREEN);\nprintln("Warning example", YELLOW);\nprintln("Error example", RED);\n`,
    },
  },
  inputdemo: {
    label: 'Live input()',
    files: {
      'main.hphp': `$name = input("Your name: ", GREEN);\nprintln("Hello, {$name}!");\n`,
    },
  },
};

const BLOCKED = new Set([
  'unsafe', 'malloc', 'free', 'memcpy', 'memset', 'ffi_load', 'ffi_call', 'heap_dump',
  'shell_exec', 'exec', 'passthru', 'proc_open', 'system', 'popen', 'pcntl_exec',
  'file_put_contents', 'fopen', 'fwrite', 'unlink', 'rename', 'mkdir', 'rmdir',
]);

function safeName(raw: string): string {
  const b = (raw || 'main.hphp').split(/[\\/]/).pop()!.replace(/[^A-Za-z0-9_.-]/g, '_');
  return (b.endsWith('.hphp') ? b : `${b}.hphp`).slice(0, 64) || 'main.hphp';
}

function ansiSegments(text: string): Array<{ text: string; color?: string; bold?: boolean }> {
  const map: Record<number, string> = {
    31: '#FF838D', 32: '#51E4B2', 33: '#F2C46D', 34: '#79CFFF',
    35: '#D4A5FF', 36: '#73D9F5', 37: '#F3F5F8', 90: '#8993A6',
    91: '#FF9EA6', 92: '#75EDC5', 93: '#F6D58E', 94: '#98DBFF',
    96: '#94E6FA', 97: '#FFFFFF',
  };
  const segs: Array<{ text: string; color?: string; bold?: boolean }> = [];
  const re = /\u001b\[([0-9;]*)m/g;
  let last = 0;
  let color: string | undefined;
  let bold = false;
  let m: RegExpExecArray | null;
  while ((m = re.exec(text)) !== null) {
    if (m.index > last) segs.push({ text: text.slice(last, m.index), color, bold });
    last = re.lastIndex;
    for (const c of (m[1] || '0').split(';').map(Number)) {
      if (c === 0) { color = undefined; bold = false; }
      else if (c === 1) bold = true;
      else if (map[c]) color = map[c];
    }
  }
  if (last < text.length) segs.push({ text: text.slice(last), color, bold });
  return segs;
}

interface CloudProj { id: string; name: string; files: Record<string, string>; }

interface Problem { file: string; line: number; col: number; message: string; }

export default function PlaygroundIDE() {
  const state = useAppState();
  const [files, setFiles] = useState<Record<string, string>>(() => ({ ...PRESETS.hello.files }));
  const [activeFile, setActiveFile] = useState('main.hphp');
  const [dirty, setDirty] = useState<Set<string>>(new Set());
  const [projId, setProjId] = useState('__local__');
  const [projName, setProjName] = useState('Untitled');
  const [cloudList, setCloudList] = useState<CloudProj[]>([]);
  const [saveLabel, setSaveLabel] = useState('Draft');

  const [sidebarOpen, setSidebarOpen] = useState(true);
  const [presetsOpen, setPresetsOpen] = useState(true);
  const [vimMode, setVimMode] = useState(false);
  const [cursor, setCursor] = useState({ line: 1, col: 1 });
  const [connectedLearn, setConnectedLearn] = useState(false);

  const [bottomTab, setBottomTab] = useState<'terminal' | 'problems'>('terminal');
  const [termText, setTermText] = useState('Ready. Press Ctrl/⌘+Enter or Run to execute on the HolyPHP 2.4.0 compiler.');
  const [termErr, setTermErr] = useState(false);
  const [running, setRunning] = useState(false);
  const [authGateMsg, setAuthGateMsg] = useState('');
  const [elapsedMs, setElapsedMs] = useState<number | null>(null);
  const [stdinVal, setStdinVal] = useState('');
  const [liveSid, setLiveSid] = useState<string | null>(null);
  const esRef = useRef<EventSource | null>(null);

  const [problems, setProblems] = useState<Problem[]>([]);
  const [cmDiags, setCmDiags] = useState<Diagnostic[]>([]);
  const diagTimerRef = useRef<number | null>(null);

  // Boot: restore draft, BroadcastChannel receiver, URL transfer
  useEffect(() => {
    try {
      const raw = JSON.parse(localStorage.getItem(DRAFT_KEY) || 'null');
      if (raw?.files && Object.keys(raw.files).length) {
        setFiles(raw.files);
        setActiveFile(raw.files[raw.active] !== undefined ? raw.active : Object.keys(raw.files)[0]);
        setProjName(raw.name || 'Untitled');
      }
      setVimMode(localStorage.getItem('hphp-vim-mode') === '1');
    } catch {}

    bridge.init(true);
    const unsub = bridge.subscribe(() => setConnectedLearn(bridge.hasPeer('learn')));
    setConnectedLearn(bridge.hasPeer('learn'));

    const openIncoming = (payload: { code: string; filename: string; autoRun?: boolean }) => {
      setFiles((prev) => {
        let name = safeName(payload.filename || 'from-learn.hphp');
        if (prev[name] !== undefined && prev[name] !== payload.code) {
          const stem = name.replace(/\.hphp$/, '');
          let n = 2;
          while (prev[`${stem}-${n}.hphp`] !== undefined) n++;
          name = `${stem}-${n}.hphp`;
        }
        setActiveFile(name);
        setDirty((d) => new Set(d).add(name));
        appStore.toast('Received example', name, 'mint');
        return { ...prev, [name]: payload.code };
      });
    };

    bridge.setReceiver(openIncoming);
    const urlPayload = bridge.consumeTransferFromUrl();
    if (urlPayload) openIncoming(urlPayload);

    return () => {
      unsub();
      esRef.current?.close();
    };
  }, []);

  // Save draft to localStorage
  useEffect(() => {
    try {
      localStorage.setItem(DRAFT_KEY, JSON.stringify({ name: projName, active: activeFile, files }));
    } catch {}
  }, [files, activeFile, projName]);

  // Load cloud projects when signed in (and open ?project=<id> if present)
  useEffect(() => {
    if (!state.user) { setCloudList([]); return; }
    fetch('/api/projects', { credentials: 'same-origin' })
      .then((r) => (r.ok ? r.json() : null))
      .then((d) => {
        if (!Array.isArray(d?.projects)) return;
        setCloudList(d.projects);
        const url = new URL(window.location.href);
        const wanted = url.searchParams.get('project');
        if (wanted) {
          const match = d.projects.find((p: CloudProj) => p.id === wanted);
          if (match && match.files && Object.keys(match.files).length > 0) {
            setFiles({ ...match.files });
            setActiveFile(match.files['main.hphp'] !== undefined ? 'main.hphp' : Object.keys(match.files)[0]);
            setProjName(match.name || 'Untitled');
            setProjId(match.id);
            setDirty(new Set());
            setSaveLabel('Saved');
            appStore.toast('Opened project', match.name, 'mint');
          }
          url.searchParams.delete('project');
          const clean = url.pathname + (url.search ? url.search : '') + url.hash;
          window.history.replaceState({}, '', clean);
        }
      })
      .catch(() => {});
  }, [state.user]);

  // Debounced live diagnostics when authenticated
  useEffect(() => {
    if (!state.user) { setProblems([]); setCmDiags([]); return; }
    if (diagTimerRef.current) window.clearTimeout(diagTimerRef.current);
    diagTimerRef.current = window.setTimeout(async () => {
      try {
        const res = await fetch('/api/check', {
          method: 'POST',
          credentials: 'same-origin',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ files, entry: activeFile }),
        });
        const data = await res.json().catch(() => ({}));
        if (data.success) {
          setProblems([]);
          setCmDiags([]);
          return;
        }
        const text = String(data.error || data.output || '');
        const parsed: Problem[] = [];
        for (const ln of text.split(/\r?\n/)) {
          const m = ln.match(/([A-Za-z0-9_.-]+\.hphp):(\d+):(\d+):\s*(?:error|warning)?:?\s*(.*)/i);
          if (m) parsed.push({ file: m[1], line: Number(m[2]), col: Number(m[3]), message: m[4].trim() });
        }
        if (!parsed.length && text.trim()) parsed.push({ file: activeFile, line: 1, col: 1, message: text.trim().slice(0, 260) });
        setProblems(parsed);
        const curSrc = files[activeFile] || '';
        const lines = curSrc.split('\n');
        const lints: Diagnostic[] = [];
        for (const p of parsed) {
          if (p.file === activeFile && p.line >= 1 && p.line <= lines.length) {
            const offset = lines.slice(0, p.line - 1).reduce((s, l) => s + l.length + 1, 0) + Math.max(0, p.col - 1);
            lints.push({ from: Math.min(offset, curSrc.length), to: Math.min(offset + 4, curSrc.length), severity: 'error', message: p.message });
          }
        }
        setCmDiags(lints);
      } catch {}
    }, 1300);
    return () => { if (diagTimerRef.current) window.clearTimeout(diagTimerRef.current); };
  }, [files, activeFile, state.user]);

  function updateCode(val: string) {
    setFiles((prev) => ({ ...prev, [activeFile]: val }));
    setDirty((d) => new Set(d).add(activeFile));
    setSaveLabel('Unsaved');
  }

  function addFile() {
    const raw = prompt('New filename (e.g. utils.hphp):', 'utils.hphp');
    if (!raw) return;
    const name = safeName(raw);
    if (files[name] !== undefined) { setActiveFile(name); return; }
    setFiles((prev) => ({ ...prev, [name]: `// ${name}\n\n` }));
    setActiveFile(name);
    setDirty((d) => new Set(d).add(name));
  }

  function deleteFile(name: string) {
    const keys = Object.keys(files);
    if (keys.length <= 1) return;
    const next = { ...files };
    delete next[name];
    setFiles(next);
    setDirty((d) => { const n = new Set(d); n.delete(name); return n; });
    if (activeFile === name) setActiveFile(Object.keys(next)[0]);
  }

  async function saveProject() {
    if (!appStore.getSnapshot().user) {
      setBottomTab('terminal');
      setAuthGateMsg('Log in to save multi-file projects to your account.');
      appStore.requireAuth('Log in to save your project.', saveProject);
      return;
    }
    let name = projName;
    if (projId === '__local__') {
      const asked = prompt('Project name:', 'My HolyPHP App');
      if (!asked) return;
      name = asked.trim() || 'My HolyPHP App';
    }
    setSaveLabel('Saving…');
    try {
      const body: Record<string, any> = { name, files };
      if (projId !== '__local__') body.id = projId;
      const res = await fetch('/api/projects', {
        method: 'POST', credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(body),
      });
      const data = await res.json().catch(() => ({}));
      if (res.ok && data.success) {
        setProjId(data.project.id);
        setProjName(data.project.name);
        setDirty(new Set());
        setSaveLabel('Saved ✓');
        setCloudList((prev) => [data.project, ...prev.filter((x) => x.id !== data.project.id)]);
        appStore.toast('Saved project', data.project.name, 'mint');
      } else {
        setSaveLabel('Save failed');
      }
    } catch {
      setSaveLabel('Save failed');
    }
  }

  function checkRestricted(): string | null {
    for (const [fn, src] of Object.entries(files)) {
      const stripped = src.replace(/\/\*[\s\S]*?\*\/|\/\/[^\r\n]*|'(?:\\.|[^'\\])*'|"(?:\\.|[^"\\])*"/g, ' ');
      const words = stripped.match(/\b[A-Za-z_][A-Za-z0-9_]*\b/g) || [];
      const hit = words.find((w) => BLOCKED.has(w.toLowerCase()));
      if (hit) return `${hit} in ${fn}`;
    }
    return null;
  }

  async function execute() {
    setAuthGateMsg('');
    setBottomTab('terminal');
    const bad = checkRestricted();
    if (bad) {
      setTermErr(true);
      setTermText(`Restricted in online sandbox: ${bad}. Shell/process calls, raw memory/FFI, and file writes are disabled.`);
      return;
    }

    setRunning(true);
    setTermErr(false);
    setTermText('Compiling & starting…\n');
    const t0 = performance.now();

    try {
      const liveRes = await fetch('/api/live/start', {
        method: 'POST', credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ files, entry: activeFile }),
      });

      if (liveRes.status === 501 || liveRes.status === 404) {
        const res = await fetch('/api/run', {
          method: 'POST', credentials: 'same-origin',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ files, entry: activeFile }),
        });
        const data = await res.json().catch(() => ({}));
        setElapsedMs(Math.round(performance.now() - t0));
        if (res.status === 401 || data.authRequired) {
          setAuthGateMsg('Log in to compile and run HolyPHP code on the server sandbox.');
          setRunning(false);
          return;
        }
        if (data.success) {
          setTermText(data.output || '(no output)');
          setTermErr(false);
          appStore.markCompiled();
        } else {
          setTermText(data.error || 'Execution failed.');
          setTermErr(true);
        }
        setRunning(false);
        return;
      }

      const data = await liveRes.json().catch(() => ({}));
      if (liveRes.status === 401 || data.authRequired) {
        setAuthGateMsg('Log in to compile and run HolyPHP code on the server sandbox.');
        setRunning(false);
        return;
      }
      if (!data.success || !data.sid) {
        setTermText(data.error || 'Failed to start.');
        setTermErr(true);
        setRunning(false);
        return;
      }

      setLiveSid(data.sid);
      let buf = '';
      const es = new EventSource(`/api/live/events?sid=${encodeURIComponent(data.sid)}`);
      esRef.current = es;
      es.onmessage = (ev) => {
        const msg = JSON.parse(ev.data);
        if (msg.type === 'out') { buf += msg.text; setTermText(buf); }
        else if (msg.type === 'end') {
          es.close(); esRef.current = null;
          setLiveSid(null); setRunning(false);
          setElapsedMs(Math.round(performance.now() - t0));
          if (msg.code === 0) appStore.markCompiled();
          else setTermErr(true);
        }
      };
      es.onerror = () => { es.close(); setLiveSid(null); setRunning(false); };
    } catch (e: any) {
      setTermText('Network error: ' + e.message);
      setTermErr(true);
      setRunning(false);
    }
  }

  function run() {
    if (!appStore.getSnapshot().user) {
      setBottomTab('terminal');
      setAuthGateMsg('Log in to compile and run your code. Your files stay intact in the editor.');
      return;
    }
    execute();
  }

  function stop() {
    if (liveSid) {
      fetch('/api/live/stop', { method: 'POST', credentials: 'same-origin', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ sid: liveSid }) }).catch(() => {});
    }
    esRef.current?.close();
    setLiveSid(null);
    setRunning(false);
    setTermText((t) => t + '\n[stopped]');
  }

  function sendStdin(e: React.FormEvent) {
    e.preventDefault();
    if (!liveSid) return;
    fetch('/api/live/input', {
      method: 'POST', credentials: 'same-origin',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ sid: liveSid, data: stdinVal + '\n' }),
    }).catch(() => {});
    setStdinVal('');
  }

  const otherSources = Object.entries(files).filter(([k]) => k !== activeFile).map(([, v]) => v);
  const segs = ansiSegments(termText);

  return (
    <div className="flex-1 flex flex-col min-h-0" style={{ background: 'var(--bg)' }}>
      {/* Slim IDE Action Bar */}
      <div className="h-11 shrink-0 border-b px-3 flex items-center justify-between gap-2 overflow-x-auto" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
        <div className="flex items-center gap-2">
          <button
            type="button"
            onClick={() => setSidebarOpen((v) => !v)}
            className="p-1.5 rounded border cursor-pointer"
            style={{ borderColor: 'var(--border)', color: 'var(--secondary)' }}
            title="Toggle explorer"
          >
            {sidebarOpen ? <PanelLeftClose size={14} /> : <PanelLeft size={14} />}
          </button>
          <select
            value={projId}
            onChange={(e) => {
              const id = e.target.value;
              if (id === '__local__') { setProjId('__local__'); setProjName('Untitled'); return; }
              const found = cloudList.find((x) => x.id === id);
              if (found) { setProjId(found.id); setProjName(found.name); setFiles(found.files); setActiveFile(Object.keys(found.files)[0]); setDirty(new Set()); setSaveLabel('Saved ✓'); }
            }}
            className="h-7 px-2 rounded border text-xs"
            style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
          >
            <option value="__local__">{projName} (local)</option>
            {cloudList.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
          </select>
          <button
            type="button"
            onClick={saveProject}
            className="inline-flex items-center gap-1 h-7 px-2.5 rounded border text-xs cursor-pointer"
            style={{ borderColor: 'var(--border)', color: 'var(--secondary)' }}
          >
            <Save size={12} /> Save
          </button>
          <span className="text-[11px] font-code hidden sm:inline" style={{ color: saveLabel.includes('✓') ? 'var(--accent)' : 'var(--muted)' }}>
            {saveLabel}
          </span>
        </div>

        <div className="flex items-center gap-2">
          {connectedLearn && (
            <span className="hidden sm:inline-flex items-center gap-1.5 px-2.5 py-0.5 rounded-full border text-[11px]" style={{ background: 'var(--accent-soft)', borderColor: 'color-mix(in srgb, var(--accent) 40%, transparent)', color: 'var(--accent)' }}>
              <span className="w-1.5 h-1.5 rounded-full" style={{ background: 'var(--accent)' }} />
              Connected to Learn
            </span>
          )}
          <button
            type="button"
            onClick={() => {
              const next = !vimMode;
              setVimMode(next);
              try { localStorage.setItem('hphp-vim-mode', next ? '1' : '0'); } catch {}
            }}
            className="h-7 px-2.5 rounded border text-xs font-code cursor-pointer"
            style={{
              background: vimMode ? 'var(--accent-soft)' : 'transparent',
              borderColor: vimMode ? 'var(--accent)' : 'var(--border)',
              color: vimMode ? 'var(--accent)' : 'var(--muted)',
            }}
          >
            Vim {vimMode ? 'ON' : 'off'}
          </button>
          {running ? (
            <button
              type="button"
              onClick={stop}
              className="inline-flex items-center gap-1.5 h-7 px-3 rounded text-xs font-semibold cursor-pointer"
              style={{ background: 'var(--error)', color: '#fff' }}
            >
              <Square size={11} /> Stop
            </button>
          ) : (
            <button
              type="button"
              onClick={run}
              className="inline-flex items-center gap-1.5 h-7 px-3 rounded text-xs font-semibold cursor-pointer"
              style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
            >
              <Play size={11} /> Run
            </button>
          )}
        </div>
      </div>

      {/* Main Split Workspace */}
      <div className="flex-1 flex min-h-0 overflow-hidden">
        {/* Explorer */}
        {sidebarOpen && (
          <aside className="w-56 shrink-0 border-r overflow-y-auto p-2.5 hidden md:flex flex-col" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="flex items-center justify-between px-2 py-1 text-[10px] font-semibold uppercase tracking-wider" style={{ color: 'var(--muted)' }}>
              <span className="flex items-center gap-1.5"><FolderOpen size={11} /> Project</span>
              <button type="button" onClick={addFile} className="p-0.5 rounded cursor-pointer hover:text-[var(--accent)]" title="New file">
                <Plus size={13} />
              </button>
            </div>
            <div className="space-y-0.5 mb-4">
              {Object.keys(files).map((fn) => {
                const act = fn === activeFile;
                return (
                  <div
                    key={fn}
                    onClick={() => setActiveFile(fn)}
                    className="group flex items-center justify-between gap-1 px-2 py-1.5 rounded text-xs font-code cursor-pointer"
                    style={{ background: act ? 'var(--accent-soft)' : 'transparent', color: act ? 'var(--accent)' : 'var(--secondary)' }}
                  >
                    <span className="flex items-center gap-1.5 truncate">
                      <FileCode size={12} />
                      <span className="truncate">{fn}</span>
                      {dirty.has(fn) && <span style={{ color: 'var(--warning)' }}>●</span>}
                    </span>
                    {Object.keys(files).length > 1 && (
                      <button
                        type="button"
                        onClick={(e) => { e.stopPropagation(); deleteFile(fn); }}
                        className="opacity-0 group-hover:opacity-100 p-0.5 rounded cursor-pointer"
                        style={{ color: 'var(--muted)' }}
                        aria-label={`Delete ${fn}`}
                      >
                        <Trash2 size={11} />
                      </button>
                    )}
                  </div>
                );
              })}
            </div>

            <button
              type="button"
              onClick={() => setPresetsOpen((v) => !v)}
              className="flex items-center gap-1 px-2 py-1 text-[10px] font-semibold uppercase tracking-wider cursor-pointer"
              style={{ color: 'var(--muted)' }}
            >
              {presetsOpen ? <ChevronDown size={12} /> : <ChevronRight size={12} />}
              Examples
            </button>
            {presetsOpen && (
              <div className="space-y-0.5 mt-1">
                {Object.entries(PRESETS).map(([k, preset]) => (
                  <button
                    key={k}
                    type="button"
                    onClick={() => {
                      setFiles({ ...preset.files });
                      setActiveFile(Object.keys(preset.files)[0]);
                      setDirty(new Set());
                      setProjId('__local__');
                      setProjName(preset.label);
                      setAuthGateMsg('');
                    }}
                    className="w-full text-left px-2.5 py-1.5 rounded text-xs cursor-pointer hover:bg-[var(--hover)]"
                    style={{ color: 'var(--secondary)' }}
                  >
                    {preset.label}
                  </button>
                ))}
              </div>
            )}
          </aside>
        )}

        {/* Editor + Bottom Execution Drawer */}
        <div className="flex-1 flex flex-col min-w-0 min-h-0">
          {/* File Tabs */}
          <div className="h-9 shrink-0 flex items-center overflow-x-auto border-b" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            {Object.keys(files).map((fn) => {
              const act = fn === activeFile;
              return (
                <div
                  key={fn}
                  onClick={() => setActiveFile(fn)}
                  className="h-full px-3 flex items-center gap-2 border-r text-xs font-code cursor-pointer whitespace-nowrap"
                  style={{
                    borderColor: 'var(--border)',
                    background: act ? 'var(--editor)' : 'transparent',
                    color: act ? 'var(--text)' : 'var(--muted)',
                    boxShadow: act ? 'inset 0 2px 0 var(--accent)' : undefined,
                  }}
                >
                  <span>{fn}</span>
                  {dirty.has(fn) && <span className="text-[10px]" style={{ color: 'var(--warning)' }}>●</span>}
                </div>
              );
            })}
            <button type="button" onClick={addFile} className="px-3 h-full text-sm cursor-pointer" style={{ color: 'var(--muted)' }} title="Add file">+</button>
          </div>

          {/* CodeMirror 6 */}
          <div className="flex-1 min-h-[180px] overflow-hidden" style={{ background: 'var(--editor)' }}>
            <CodeEditor
              value={files[activeFile] || ''}
              onChange={updateCode}
              onRun={run}
              onSave={saveProject}
              onCursor={(line, col) => setCursor({ line, col })}
              vimMode={vimMode}
              showSignatureHelp
              extraSources={otherSources}
              diagnostics={cmDiags}
              minHeight="180px"
            />
          </div>

          {/* Execution / Problems Drawer */}
          <div className="h-[220px] shrink-0 border-t flex flex-col" style={{ background: 'var(--surface)', borderColor: 'var(--border)' }}>
            <div className="h-9 shrink-0 px-3 flex items-center justify-between border-b" style={{ background: 'var(--raised)', borderColor: 'var(--border)' }}>
              <div className="flex items-center gap-1">
                <button
                  type="button"
                  onClick={() => setBottomTab('terminal')}
                  className="inline-flex items-center gap-1.5 px-2.5 py-1 rounded text-xs font-medium cursor-pointer"
                  style={{ color: bottomTab === 'terminal' ? 'var(--accent)' : 'var(--muted)', background: bottomTab === 'terminal' ? 'var(--surface)' : 'transparent' }}
                >
                  <Terminal size={12} /> Terminal {elapsedMs !== null ? `· ${elapsedMs}ms` : ''}
                </button>
                <button
                  type="button"
                  onClick={() => setBottomTab('problems')}
                  className="inline-flex items-center gap-1.5 px-2.5 py-1 rounded text-xs font-medium cursor-pointer"
                  style={{ color: bottomTab === 'problems' ? 'var(--warning)' : 'var(--muted)', background: bottomTab === 'problems' ? 'var(--surface)' : 'transparent' }}
                >
                  <AlertCircle size={12} /> Problems
                  {problems.length > 0 && (
                    <span className="px-1.5 rounded-full text-[10px] font-code" style={{ background: 'color-mix(in srgb, var(--error) 20%, transparent)', color: 'var(--error)' }}>
                      {problems.length}
                    </span>
                  )}
                </button>
              </div>
              <button
                type="button"
                onClick={() => { setTermText(''); setElapsedMs(null); setAuthGateMsg(''); }}
                className="text-[11px] cursor-pointer px-2 py-0.5 rounded"
                style={{ color: 'var(--muted)' }}
              >
                Clear
              </button>
            </div>

            {bottomTab === 'terminal' ? (
              <div className="flex-1 flex flex-col min-h-0">
                {authGateMsg && !state.user ? (
                  <div className="flex-1 flex flex-col items-center justify-center p-4 text-center" style={{ background: 'var(--editor)' }}>
                    <Lock size={18} style={{ color: 'var(--accent)' }} className="mb-2" />
                    <div className="text-sm font-semibold mb-1">Log in to execute code</div>
                    <p className="text-xs max-w-sm mb-3" style={{ color: 'var(--muted)' }}>{authGateMsg}</p>
                    <div className="flex flex-wrap justify-center gap-2">
                      <button
                        type="button"
                        onClick={() => appStore.startGithubLogin()}
                        disabled={!state.githubEnabled}
                        className="inline-flex items-center gap-1.5 px-3.5 py-1.5 rounded-[var(--radius-sm)] border text-xs font-medium cursor-pointer disabled:opacity-50"
                        style={{ background: 'var(--raised)', borderColor: 'var(--border)', color: 'var(--text)' }}
                      >
                        <Github size={13} />
                        Continue with GitHub
                      </button>
                      <button
                        type="button"
                        onClick={() => appStore.openAuth('login', authGateMsg, execute)}
                        className="px-3.5 py-1.5 rounded-[var(--radius-sm)] text-xs font-semibold cursor-pointer"
                        style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}
                      >
                        Log in
                      </button>
                      <button
                        type="button"
                        onClick={() => appStore.openAuth('register', authGateMsg, execute)}
                        className="px-3.5 py-1.5 rounded-[var(--radius-sm)] border text-xs font-medium cursor-pointer"
                        style={{ borderColor: 'var(--border)', color: 'var(--text)' }}
                      >
                        Create account
                      </button>
                    </div>
                  </div>
                ) : (
                  <>
                    <pre className="flex-1 m-0 p-3 overflow-y-auto text-xs font-code whitespace-pre-wrap break-words" style={{ background: 'var(--editor)', color: termErr ? 'var(--error)' : 'var(--text)' }}>
                      {segs.map((s, i) => (
                        <span key={i} style={{ color: s.color, fontWeight: s.bold ? 700 : undefined }}>{s.text}</span>
                      ))}
                    </pre>
                    {liveSid && (
                      <form onSubmit={sendStdin} className="flex gap-2 p-2 border-t" style={{ borderColor: 'var(--border)', background: 'var(--surface)' }}>
                        <input
                          value={stdinVal}
                          onChange={(e) => setStdinVal(e.target.value)}
                          placeholder="Type input() response and press Enter…"
                          className="flex-1 h-8 px-2.5 rounded border text-xs font-code outline-none"
                          style={{ background: 'var(--bg)', borderColor: 'var(--border)', color: 'var(--text)' }}
                        />
                        <button type="submit" className="px-3 h-8 rounded text-xs font-semibold cursor-pointer" style={{ background: 'var(--accent)', color: 'var(--on-accent)' }}>
                          Send
                        </button>
                      </form>
                    )}
                  </>
                )}
              </div>
            ) : (
              <div className="flex-1 overflow-y-auto p-2" style={{ background: 'var(--editor)' }}>
                {problems.length === 0 ? (
                  <div className="p-4 text-xs flex items-center gap-2" style={{ color: 'var(--muted)' }}>
                    <Sparkles size={13} style={{ color: 'var(--accent)' }} />
                    {state.user ? 'No compiler or borrow errors.' : 'Log in to run automatic compiler diagnostics.'}
                  </div>
                ) : (
                  problems.map((p, i) => (
                    <button
                      key={i}
                      type="button"
                      onClick={() => setActiveFile(files[p.file] !== undefined ? p.file : activeFile)}
                      className="w-full text-left flex gap-3 px-3 py-1.5 rounded text-xs hover:bg-[var(--hover)] cursor-pointer"
                    >
                      <span className="font-code shrink-0" style={{ color: 'var(--muted)' }}>{p.file}:{p.line}:{p.col}</span>
                      <span style={{ color: 'var(--error)' }}>{p.message}</span>
                    </button>
                  ))
                )}
              </div>
            )}
          </div>
        </div>
      </div>

      {/* Status Bar */}
      <div className="h-6 shrink-0 border-t px-3 flex items-center justify-between text-[11px] font-code" style={{ background: 'var(--surface)', borderColor: 'var(--border)', color: 'var(--muted)' }}>
        <span className="flex items-center gap-2">
          <span className="w-1.5 h-1.5 rounded-full" style={{ background: running ? 'var(--warning)' : 'var(--accent)' }} />
          {running ? 'Running' : vimMode ? 'Vim' : 'Ready'}
        </span>
        <span className="hidden sm:inline">HolyPHP 2.4.0 · Spaces: 4 · UTF-8</span>
        <span className="tabular-nums">Ln {cursor.line}, Col {cursor.col}</span>
      </div>
    </div>
  );
}
