#!/usr/bin/env node
/**
 * Zero-legacy canonical data extractor for HolyPHP 2.4.0 (hphp.ch).
 * Reads ONLY raw repository sources:
 *   - packages/extension/hphp/data/builtins.json (595 builtins)
 *   - packages/lib/<name>/hphp.json + bundled.txt + real .hphp source files
 *   - Verified benchmark facts (benchmarks/RESULTS.md + official PR #640)
 * Outputs:
 *   - site/src/generated/builtins.json
 *   - site/src/generated/packages.json
 *   - site/src/generated/benchmarks.json
 *   - site/src/generated/reference.json (concise structured language reference)
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const SITE_ROOT = path.resolve(__dirname, '..');
const REPO_ROOT = path.resolve(SITE_ROOT, '..');
const OUT_DIR = path.join(SITE_ROOT, 'src', 'generated');
fs.mkdirSync(OUT_DIR, { recursive: true });

/* ---------------- 1. Built-ins (595) ---------------- */
const CATS = [
  ['Strings', /^str|chr|ord|trim|ucfirst|lcfirst|nl2br|sprintf|printf|vsprintf|wordwrap|similar|levenshtein|number_format|html|url|bin2hex|hex2bin|join|implode|explode|addslashes|stripslashes|soundex|metaphone|nl2|quotemeta/],
  ['Regex', /^preg_/],
  ['Arrays', /^array_|in_array|sort|rsort|usort|ksort|asort|krsort|arsort|shuffle|range|compact|extract|count|sizeof|array$|key|current|next|prev|reset|end|each|list|push|pop|shift|splice|slice|merge|map|filter|reduce|walk|flip|fill|search|diff|intersect|sum|product|reverse|unique|column|combine|chunk|pad|keys|values/],
  ['Math', /^(abs|ceil|floor|round|sqrt|pow|intdiv|fmod|log|log2|log10|exp|sin|cos|tan|asin|acos|atan|pi|deg2rad|rad2deg|min|max|rand|mt_rand|mt_srand|srand|is_nan|is_finite|is_infinite|hypot|lcg_value|bcadd|bcsub|bcdiv|bcmul|number)/],
  ['Types & vars', /^(is_|settype|gettype|intval|floatval|strval|boolval|empty|isset|unset|var_dump|print_r|var_export|serialize|unserialize|json_|define|defined|constant|get_class|method_exists|property_exists|call_user_func|func_get_args|func_num_args|type_of|typeof)/],
  ['Time', /^(time|microtime|hrtime|sleep|usleep|sleep_ms|date|mktime|strtotime|checkdate|strftime|getdate|localtime|gmdate|exit|die)/],
  ['Filesystem & I/O', /^(file|fopen|fwrite|fread|fclose|fgets|feof|fgetc|file_get_contents|file_put_contents|unlink|rename|copy|mkdir|rmdir|is_dir|is_file|is_readable|is_writable|filesize|scandir|opendir|readdir|exec|system|shell_exec|passthru|proc_|readline|stream_|php_sapi|phpversion|php_uname|php_|getenv|putenv|memory_get|gc_|sys_|bindec|octdec|hexdec|getcwd|touch|realpath|dirname|basename|pathinfo)/],
  ['HTTP & MySQL', /^http_|parse_url|mysql_/],
  ['Crypto & Encoding', /^(md5|sha1|sha256|crc32|hash_|password_|base64_|urlencode|urldecode|rawurlencode|rawurldecode|random_bytes|random_int|crypt)/],
  ['Desktop UI', /^ui_/],
  ['Unsafe & FFI', /^(free|memcpy|memset|ffi_|heap_dump)/],
];

const BLOCKED_IN_SANDBOX = new Set([
  'unsafe', 'malloc', 'free', 'memcpy', 'memset', 'ffi_load', 'ffi_call', 'heap_dump',
  'shell_exec', 'exec', 'passthru', 'proc_open', 'proc_get_status', 'proc_start',
  'proc_read', 'proc_read_err', 'proc_write', 'proc_alive', 'proc_exit', 'proc_close',
  'proc_kill', 'system', 'popen', 'pcntl_exec', 'call_user_func',
  'holy_maxout_start', 'holy_challenge_start', 'thr_spawn', 'thr_parallel_map',
  'file_put_contents', 'fopen', 'fwrite', 'fclose', 'mkdir', 'rmdir', 'unlink',
  'rename', 'copy', 'touch',
]);

function categoryOf(name) {
  for (const [cat, re] of CATS) {
    if (re.test(name)) return cat;
  }
  return 'Other';
}

function slugify(s) {
  return String(s).toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
}

const rawBuiltins = JSON.parse(
  fs.readFileSync(path.join(REPO_ROOT, 'packages/extension/hphp/data/builtins.json'), 'utf8')
).builtins || [];

function fixRawQuotedNewlines(code) {
  const src = String(code || '');
  let out = '';
  let inDouble = false;
  let inSingle = false;
  for (let i = 0; i < src.length; i++) {
    const ch = src[i];
    if (ch === '\\' && (inDouble || inSingle) && i + 1 < src.length) {
      out += ch + src[i + 1];
      i++;
      continue;
    }
    if (ch === '"' && !inSingle) { inDouble = !inDouble; out += ch; continue; }
    if (ch === "'" && !inDouble) { inSingle = !inSingle; out += ch; continue; }
    if (ch === '\n' && inDouble) { out += '\\n'; continue; }
    out += ch;
  }
  return out;
}

const builtins = rawBuiltins.map((b) => {
  const ex = fixRawQuotedNewlines(String(b.example || '').replace(/\r\n/g, '\n').trim());
  const words = ex.match(/\b[A-Za-z_][A-Za-z0-9_]*\b/g) || [];
  const blocked =
    Boolean(b.unsafe) ||
    Boolean(b.authoredNoCode) ||
    /^(ui_|stream_|mysql_|http_|https_|ffi_|proc_|socket_)/.test(b.name) ||
    BLOCKED_IN_SANDBOX.has(b.name.toLowerCase()) ||
    words.some((w) => BLOCKED_IN_SANDBOX.has(w.toLowerCase()));
  const cat = categoryOf(b.name);
  return {
    name: b.name,
    sig: b.sig || `${b.name}()`,
    desc: b.desc || '',
    params: Array.isArray(b.params)
      ? b.params.map((p) => ({
          name: p.name || '',
          type: p.type || 'mixed',
          description: p.description || '',
          optional: Boolean(p.optional),
          variadic: Boolean(p.variadic),
        }))
      : [],
    returns: b.returns || '',
    example: ex,
    exampleOutput: String(b.exampleOutput || '').replace(/\r\n/g, '\n').trim(),
    seeAlso: Array.isArray(b.seeAlso) ? b.seeAlso : [],
    unsafe: Boolean(b.unsafe),
    runnable: Boolean(ex && !blocked),
    category: cat,
    categorySlug: slugify(cat),
  };
}).sort((a, b) => a.name.localeCompare(b.name));

fs.writeFileSync(path.join(OUT_DIR, 'builtins.json'), JSON.stringify(builtins, null, 2));
console.log(`Extracted ${builtins.length} builtins.`);

/* ---------------- 2. Packages (auto-parsed from real .hphp sources) ---------------- */
const LIB_DIR = path.join(REPO_ROOT, 'packages/lib');
const bundledPath = path.join(LIB_DIR, 'bundled.txt');
const bundledSet = new Set(
  fs.existsSync(bundledPath)
    ? fs.readFileSync(bundledPath, 'utf8')
        .split(/\r?\n/)
        .map((l) => l.replace(/#.*/, '').trim())
        .filter(Boolean)
    : []
);

function parseDocAbove(lines, lineIdx) {
  const doc = [];
  let i = lineIdx - 1;
  while (i >= 0 && lines[i].trim() === '') i--;
  if (i >= 0 && lines[i].trim().endsWith('*/')) {
    while (i >= 0) {
      const cleaned = lines[i].trim().replace(/^\/?\*+\/?/, '').replace(/\*+\/$/, '').trim();
      if (cleaned && !cleaned.startsWith('@')) doc.unshift(cleaned);
      if (lines[i].trim().startsWith('/*')) break;
      i--;
    }
    return doc.join(' ').trim();
  }
  while (i >= 0 && lines[i].trim().startsWith('//')) {
    doc.unshift(lines[i].trim().replace(/^\/\/\s?/, ''));
    i--;
  }
  return doc.join(' ').trim();
}

function parseHphpSymbols(source, relFile) {
  const lines = source.replace(/\r\n/g, '\n').split('\n');
  const classes = [];
  const enums = [];
  const interfaces = [];
  const functions = [];
  const constants = [];

  let i = 0;
  let braceDepth = 0;
  while (i < lines.length) {
    const raw = lines[i];
    const trimmed = raw.trim();

    if (braceDepth === 0) {
      // class / interface / enum
      const clsMatch = trimmed.match(/^(?:(?:abstract|final)\s+)?(class|interface|enum)\s+([A-Za-z_][A-Za-z0-9_]*)(.*)$/);
      if (clsMatch) {
        const kind = clsMatch[1];
        const name = clsMatch[2];
        const doc = parseDocAbove(lines, i);
        const startLine = i + 1;

        // Collect body lines until matching closing brace
        let d = 0;
        let started = false;
        let j = i;
        const bodyLines = [];
        while (j < lines.length) {
          const ln = lines[j];
          for (const ch of ln) {
            if (ch === '{') { d++; started = true; }
            else if (ch === '}') { d--; }
          }
          bodyLines.push({ line: j + 1, text: ln });
          if (started && d === 0) break;
          j++;
        }

        if (kind === 'enum') {
          const cases = [];
          for (const bl of bodyLines) {
            const cm = bl.text.trim().match(/^case\s+([A-Za-z_][A-Za-z0-9_]*)/);
            if (cm) cases.push(cm[1]);
          }
          enums.push({ name, cases, doc, line: startLine, file: relFile });
        } else {
          const properties = [];
          const methods = [];
          let innerDepth = 0;
          for (let k = 0; k < bodyLines.length; k++) {
            const t = bodyLines[k].text.trim();
            if (innerDepth === 1 && !t.startsWith('//') && !t.startsWith('/*')) {
              const mm = t.match(/^(?:(pub|public|private|protected)\s+)?(?:(static)\s+)?function\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)(?:\s*:\s*([A-Za-z0-9_|?<>,\s]+?))?(?:\s*[{;]|$)/);
              if (mm) {
                const vis = mm[1] || 'pub';
                const isStatic = Boolean(mm[2]);
                const mname = mm[3];
                const params = mm[4].trim();
                const ret = mm[5] ? `: ${mm[5].trim()}` : '';
                if (vis !== 'private') {
                  methods.push({
                    name: mname,
                    sig: `${mname}(${params})${ret}`,
                    vis,
                    static: isStatic,
                    doc: parseDocAbove(lines, bodyLines[k].line - 1),
                    line: bodyLines[k].line,
                  });
                }
              } else {
                const pm = t.match(/^(pub|public|protected)\s+(?:(static)\s+)?(?:([A-Za-z0-9_|?<>]+)\s+)?\$([A-Za-z_][A-Za-z0-9_]*)/);
                if (pm) {
                  properties.push({
                    name: `$${pm[4]}`,
                    type: pm[3] || 'mixed',
                    vis: pm[1],
                    static: Boolean(pm[2]),
                    line: bodyLines[k].line,
                  });
                }
              }
            }
            for (const ch of bodyLines[k].text) {
              if (ch === '{') innerDepth++;
              else if (ch === '}') innerDepth--;
            }
          }
          if (kind === 'interface') {
            interfaces.push({ name, methods, doc, line: startLine, file: relFile });
          } else {
            classes.push({ name, properties, methods, doc, line: startLine, file: relFile });
          }
        }
        i = j + 1;
        continue;
      }

      // Top-level function
      const fnMatch = trimmed.match(/^function\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)(?:\s*:\s*([A-Za-z0-9_|?<>,\s]+?))?(?:\s*[{;]|$)/);
      if (fnMatch) {
        const name = fnMatch[1];
        if (!name.startsWith('_')) {
          const ret = fnMatch[3] ? `: ${fnMatch[3].trim()}` : '';
          functions.push({
            name,
            sig: `${name}(${fnMatch[2].trim()})${ret}`,
            doc: parseDocAbove(lines, i),
            line: i + 1,
            file: relFile,
          });
        }
      }

      // Top-level const
      const constMatch = trimmed.match(/^const\s+([A-Z_][A-Z0-9_]*)\s*=/);
      if (constMatch) {
        constants.push({ name: constMatch[1], line: i + 1, file: relFile });
      }
    }

    for (const ch of raw) {
      if (ch === '{') braceDepth++;
      else if (ch === '}' && braceDepth > 0) braceDepth--;
    }
    i++;
  }

  return { classes, enums, interfaces, functions, constants };
}

function listHphpFiles(dir, base = dir) {
  const out = [];
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, e.name);
    if (e.isDirectory() && e.name !== 'tests' && e.name !== 'examples') {
      out.push(...listHphpFiles(full, base));
    } else if (e.isFile() && e.name.endsWith('.hphp')) {
      out.push({ full, rel: path.relative(base, full).replace(/\\/g, '/') });
    }
  }
  return out;
}

const PKG_CATEGORIES = {
  http: 'Web & Networking',
  async: 'Web & Networking',
  websocket: 'Web & Networking',
  router: 'Web & Networking',
  url: 'Web & Networking',
  ratelimit: 'Web & Networking',
  testing: 'Tooling & CLI',
  test: 'Tooling & CLI',
  cli: 'Tooling & CLI',
  cliargs: 'Tooling & CLI',
  ansi: 'Tooling & CLI',
  table: 'Tooling & CLI',
  logger: 'Tooling & CLI',
  dotenv: 'Tooling & CLI',
  lexer: 'Tooling & CLI',
  thread: 'Concurrency',
  holyui: 'Desktop & Markup',
  html: 'Desktop & Markup',
  markdown: 'Data Formats',
  csv: 'Data Formats',
  toml: 'Data Formats',
  yaml: 'Data Formats',
  xml: 'Data Formats',
  ini: 'Data Formats',
  envfile: 'Data Formats',
  jwt: 'Security & Encoding',
  totp: 'Security & Encoding',
  password: 'Security & Encoding',
  cipher: 'Security & Encoding',
  checksum: 'Security & Encoding',
  base32: 'Security & Encoding',
  bitset: 'Data Structures',
  bloom: 'Data Structures',
  collections: 'Data Structures',
  graph: 'Data Structures',
  heap: 'Data Structures',
  lru: 'Data Structures',
  ringbuffer: 'Data Structures',
  set: 'Data Structures',
  trie: 'Data Structures',
  str: 'Text & Strings',
  diff: 'Text & Strings',
  format: 'Text & Strings',
  fuzzy: 'Text & Strings',
  glob: 'Text & Strings',
  plural: 'Text & Strings',
  template: 'Text & Strings',
  color: 'Math, Time & IDs',
  cron: 'Math, Time & IDs',
  datetime: 'Math, Time & IDs',
  stats: 'Math, Time & IDs',
  uuid: 'Math, Time & IDs',
  di: 'Application Logic',
  event: 'Application Logic',
  fsm: 'Application Logic',
  retry: 'Application Logic',
  sanitize: 'Application Logic',
  semver: 'Application Logic',
  validate: 'Application Logic',
};

const packages = [];
for (const entry of fs.readdirSync(LIB_DIR, { withFileTypes: true })) {
  if (!entry.isDirectory()) continue;
  const name = entry.name;
  if (name === 'ide') continue; // standalone IDE app, not a library
  const pkgDir = path.join(LIB_DIR, name);
  const manifestPath = path.join(pkgDir, 'hphp.json');
  if (!fs.existsSync(manifestPath)) continue;

  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  const files = listHphpFiles(pkgDir);
  const api = { classes: [], enums: [], interfaces: [], functions: [], constants: [] };
  for (const f of files) {
    const src = fs.readFileSync(f.full, 'utf8');
    const parsed = parseHphpSymbols(src, f.rel);
    api.classes.push(...parsed.classes);
    api.enums.push(...parsed.enums);
    api.interfaces.push(...parsed.interfaces);
    api.functions.push(...parsed.functions);
    api.constants.push(...parsed.constants);
  }
  const symbolCount =
    api.classes.length +
    api.classes.reduce((n, c) => n + c.methods.length, 0) +
    api.enums.length +
    api.interfaces.length +
    api.functions.length +
    api.constants.length;

  const entryFile = manifest.entry || `${name}.hphp`;
  const entryFull = path.join(pkgDir, entryFile);
  let sourcePreview = '';
  let sourceLines = 0;
  if (fs.existsSync(entryFull)) {
    const raw = fs.readFileSync(entryFull, 'utf8').replace(/\r\n/g, '\n');
    const lines = raw.split('\n');
    sourceLines = lines.length;
    sourcePreview = lines.slice(0, 220).join('\n');
  }

  // Optional package examples from packages/lib/<name>/examples/*.hphp
  const examples = [];
  const exDir = path.join(pkgDir, 'examples');
  if (fs.existsSync(exDir)) {
    for (const ef of fs.readdirSync(exDir).filter((x) => x.endsWith('.hphp')).sort()) {
      examples.push({
        file: ef,
        title: ef.replace(/^\d+-|\.hphp$/g, '').replace(/[-_]/g, ' '),
        code: fs.readFileSync(path.join(exDir, ef), 'utf8').replace(/\r\n/g, '\n').trim(),
      });
    }
  }

  packages.push({
    name,
    version: manifest.version || '1.0.0',
    description: manifest.description || '',
    author: manifest.author || 'HolyPHP',
    require: manifest.require || {},
    entry: entryFile,
    source: bundledSet.has(name) ? 'core' : 'official',
    category: PKG_CATEGORIES[name] || 'Utilities',
    symbolCount,
    fileCount: files.length,
    sourceLines,
    sourcePreview,
    api,
    examples,
  });
}

packages.sort((a, b) => a.name.localeCompare(b.name));
fs.writeFileSync(path.join(OUT_DIR, 'packages.json'), JSON.stringify(packages, null, 2));
console.log(
  `Extracted ${packages.length} packages (${packages.reduce((s, p) => s + p.symbolCount, 0)} real API symbols).`
);

/* ---------------- 3. Verified Benchmarks ---------------- */
const benchmarks = {
  challenge: {
    title: '$12 Server Challenge',
    subtitle: '5-minute sustained hold · 1 vCPU, 2 GB RAM, no swap, SQLite WAL (synchronous=NORMAL)',
    date: '2026-12',
    sourceUrl: 'https://github.com/arjaythedev/twelve-dollar-server-challenge/pull/640',
    rows: [
      { lang: 'Rust', vus: 310000, cpuPerReq: null, note: 'Top official leaderboard entry', highlight: false },
      { lang: 'HolyPHP 2.4.0', vus: 304000, cpuPerReq: 25, note: 'PR #640 · direct io_uring + SQLite WAL (42/42 checks)', highlight: true },
      { lang: 'C', vus: 290000, cpuPerReq: null, note: 'Official leaderboard entry', highlight: false },
      { lang: 'C#', vus: 280000, cpuPerReq: null, note: 'Official leaderboard entry', highlight: false },
      { lang: 'Swift', vus: 280000, cpuPerReq: null, note: 'Official leaderboard entry', highlight: false },
      { lang: 'PHP', vus: null, cpuPerReq: null, note: 'Not compared under identical submission rules here', highlight: false },
      { lang: 'Python', vus: null, cpuPerReq: null, note: 'Not compared under identical submission rules here', highlight: false },
    ],
    methodology:
      'Official run on a DigitalOcean Basic droplet (Ubuntu 24.04 x86-64, 1 vCPU, 2 GB RAM, no swap) with fixed schema (50k users, 500k posts, 2M likes). Acceptance criteria: 5-minute hold with p95 < 500 ms, p99 < 1000 ms, < 1% HTTP errors, and 42/42 conformance checks. Unavailable figures are marked with an em dash.',
  },
  sqlite: {
    title: 'SQLite Microbenchmarks',
    subtitle: 'Paired A/B median of 15 rounds · unix-excl locking · tmpfs · WSL2 Ubuntu 24.04',
    date: '2026-11-19',
    sourceUrl: 'https://github.com/Elifoxcoder/holyphp/blob/main/benchmarks/RESULTS.md',
    rows: [
      { workload: 'B-tree cursor scan (20 rows)', baselineNs: 546, finalNs: 544, mallocs: '0.00', bytes: '0 B' },
      { workload: 'Point primary-key read', baselineNs: 983, finalNs: 902, mallocs: '1.00', bytes: '163 B' },
      { workload: 'Index range scan (20 rows)', baselineNs: 2452, finalNs: 2336, mallocs: '0.00', bytes: '0 B' },
      { workload: 'Statement prepare (point)', baselineNs: 2480, finalNs: 2384, mallocs: '0.00', bytes: '0 B' },
      { workload: 'Indexed insert (100/commit)', baselineNs: 3301, finalNs: 3133, mallocs: '0.05', bytes: '215 B' },
      { workload: 'Feed aggregate (20 rows JSON)', baselineNs: 35260, finalNs: 33160, mallocs: '28.00', bytes: '21,377 B' },
    ],
    methodology:
      'Recorded via benchmarks/sqlite/run.sh --iters 50000 --repeat 15 comparing baseline (-O2) vs final (-O3 with SQLITE_OMIT_DEPRECATED, SQLITE_OMIT_DECLTYPE, SQLITE_OMIT_COMPILEOPTION_DIAGS). Allocation counts measured with LD_PRELOAD over glibc malloc.',
  },
};

fs.writeFileSync(path.join(OUT_DIR, 'benchmarks.json'), JSON.stringify(benchmarks, null, 2));
console.log('Wrote benchmarks.json.');
