#!/usr/bin/env node
/**
 * Deep documentation data extractor for HolyPHP 3.0.0 (hphp.ch).
 * Reads ONLY raw repository sources + curated guides:
 *   - packages/extension/hphp/data/builtins.json (595 builtins)
 *   - site/scripts/builtin-guides.mjs (curated deep docs for everyday builtins)
 *   - packages/lib/<name>/hphp.json + bundled.txt + all .hphp source files
 *   - tests/positive/lib_<name>.hphp (real compiler-verified library examples)
 *
 * Outputs (keeping client bundles lean!):
 *   - site/src/generated/builtins.json         (compact, client-safe)
 *   - site/src/generated/builtins-full.json    (deep SSG-only, for /reference/builtins/[name]/)
 *   - site/src/generated/packages-summary.json (compact, client-safe)
 *   - site/src/generated/packages.json         (full SSG-only, for /packages/[name]/)
 *   - site/src/generated/benchmarks.json       (verified benchmark facts)
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { BUILTIN_GUIDES } from './builtin-guides.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const SITE_ROOT = path.resolve(__dirname, '..');
const REPO_ROOT = path.resolve(SITE_ROOT, '..');
const OUT_DIR = path.join(SITE_ROOT, 'src', 'generated');
fs.mkdirSync(OUT_DIR, { recursive: true });

/* ---------------- Shared helpers ---------------- */
function slugify(s) {
  return String(s).toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
}

function splitTopLevel(raw, sep = ',') {
  const parts = [];
  let cur = '';
  let parens = 0;
  let brackets = 0;
  let angles = 0;
  let inSingle = false;
  let inDouble = false;
  for (let i = 0; i < raw.length; i++) {
    const ch = raw[i];
    if (ch === '\\' && (inSingle || inDouble) && i + 1 < raw.length) {
      cur += ch + raw[i + 1];
      i++;
      continue;
    }
    if (ch === "'" && !inDouble) { inSingle = !inSingle; cur += ch; continue; }
    if (ch === '"' && !inSingle) { inDouble = !inDouble; cur += ch; continue; }
    if (!inSingle && !inDouble) {
      if (ch === '(') parens++;
      else if (ch === ')') parens = Math.max(0, parens - 1);
      else if (ch === '[') brackets++;
      else if (ch === ']') brackets = Math.max(0, brackets - 1);
      else if (ch === '<') angles++;
      else if (ch === '>') angles = Math.max(0, angles - 1);
      else if (ch === sep && parens === 0 && brackets === 0 && angles === 0) {
        if (cur.trim()) parts.push(cur.trim());
        cur = '';
        continue;
      }
    }
    cur += ch;
  }
  if (cur.trim()) parts.push(cur.trim());
  return parts;
}

/** Parse PHP/HolyPHP parameter list (supports bracketed optionals, defaults, byRef, variadic). */
function parseParamList(rawStr) {
  const s = String(rawStr || '').trim();
  if (!s) return [];

  // Handle PHP.net bracketed optional groups like: `int $a[, int $b[, int $c]]`
  const params = [];
  let i = 0;
  let optDepth = 0;
  let buf = '';
  let parens = 0;
  let angles = 0;
  let inSingle = false;
  let inDouble = false;

  const flush = (optionalFlag) => {
    const token = buf.trim().replace(/^,\s*/, '').replace(/,\s*$/, '').trim();
    buf = '';
    if (!token || token === '…' || token === '...') return;
    const parsed = parseSingleParam(token, optionalFlag);
    if (parsed) params.push(parsed);
  };

  while (i < s.length) {
    const ch = s[i];
    if (ch === '\\' && (inSingle || inDouble) && i + 1 < s.length) {
      buf += ch + s[i + 1];
      i++;
      continue;
    }
    if (ch === "'" && !inDouble) { inSingle = !inSingle; buf += ch; i++; continue; }
    if (ch === '"' && !inSingle) { inDouble = !inDouble; buf += ch; i++; continue; }
    if (!inSingle && !inDouble) {
      if (ch === '(') { parens++; buf += ch; i++; continue; }
      if (ch === ')') { parens = Math.max(0, parens - 1); buf += ch; i++; continue; }
      if (ch === '<') { angles++; buf += ch; i++; continue; }
      if (ch === '>') { angles = Math.max(0, angles - 1); buf += ch; i++; continue; }
      if (ch === '[' && parens === 0 && angles === 0) {
        // Distinguish `[Type]` array type syntax vs `[, $opt]` optional marker
        const rest = s.slice(i + 1);
        const isOptionalBracket = /^\s*,|^\s*\$|^\s*[A-Za-z_][A-Za-z0-9_|?]*\s+(?:&|\.\.\.)?\$|^\s*\.\.\.\$/.test(rest);
        if (isOptionalBracket) {
          flush(optDepth > 0);
          optDepth++;
          i++;
          continue;
        }
      }
      if (ch === ']' && optDepth > 0 && parens === 0 && angles === 0) {
        flush(true);
        optDepth--;
        i++;
        continue;
      }
      if (ch === ',' && parens === 0 && angles === 0) {
        flush(optDepth > 0);
        i++;
        continue;
      }
    }
    buf += ch;
    i++;
  }
  flush(optDepth > 0);
  return params;
}

function parseSingleParam(rawToken, forceOptional = false) {
  let token = rawToken.trim();
  if (!token) return null;
  let defaultVal = '';
  // Split default value at top-level '='
  let eqIdx = -1;
  let inS = false, inD = false, p = 0, b = 0;
  for (let i = 0; i < token.length; i++) {
    const ch = token[i];
    if (ch === '\\' && (inS || inD)) { i++; continue; }
    if (ch === "'" && !inD) inS = !inS;
    else if (ch === '"' && !inS) inD = !inD;
    else if (!inS && !inD) {
      if (ch === '(') p++;
      else if (ch === ')') p--;
      else if (ch === '[') b++;
      else if (ch === ']') b--;
      else if (ch === '=' && token[i + 1] !== '>' && p === 0 && b === 0) { eqIdx = i; break; }
    }
  }
  if (eqIdx !== -1) {
    defaultVal = token.slice(eqIdx + 1).trim();
    token = token.slice(0, eqIdx).trim();
  }
  const optional = forceOptional || defaultVal !== '' || token.endsWith('?');
  if (token.endsWith('?')) token = token.slice(0, -1).trim();

  // Match optional type, optional &, optional ..., $name (or bare name)
  const m = token.match(/^(?:(.+?)\s+)?(&)?(\.\.\.)?(\$[A-Za-z_][A-Za-z0-9_]*|[A-Za-z_][A-Za-z0-9_]*)$/);
  if (!m) {
    return { name: token, type: 'mixed', optional, defaultVal, byRef: false, variadic: false, description: '' };
  }
  let type = (m[1] || 'mixed').trim();
  const byRef = Boolean(m[2]);
  const variadic = Boolean(m[3]);
  let name = m[4];
  if (!name.startsWith('$')) name = `$${name}`;
  if (type === '$') type = 'mixed';
  return { name, type, optional: optional || variadic, defaultVal, byRef, variadic, description: '' };
}

function humanizeIdent(name) {
  return String(name || '')
    .replace(/^\$/, '')
    .replace(/^[a-z]+__/, '')
    .replace(/^(str|array|http|sqlite|ui|bt|sb|iarr|chan|mutex|thr|epoll|uring|stream|yaml|toml|csv|xml|ini|jwt|totp|cli|ansi|ws|url|semver|validate|sanitize|fuzzy|diff|glob|plural|format|cron|dt|uuid|stats|color|fsm|retry|event|di|bloom|bitset|graph|heap|lru|rb|set|trie|md|html|lexer)_/, '')
    .replace(/([a-z0-9])([A-Z])/g, '$1 $2')
    .replace(/[_-]+/g, ' ')
    .trim()
    .toLowerCase();
}

/* ---------------- 1. Built-ins (595) ---------------- */
const CATS = [
  ['Strings', /^str|chr|ord|trim|ucfirst|lcfirst|nl2br|sprintf|printf|vsprintf|wordwrap|similar|levenshtein|number_format|html|url|bin2hex|hex2bin|join|implode|explode|addslashes|stripslashes|soundex|metaphone|nl2|quotemeta/],
  ['Regex', /^preg_/],
  ['Arrays', /^array_|in_array|sort|rsort|usort|ksort|asort|krsort|arsort|shuffle|range|compact|extract|count|sizeof|array$|key|current|next|prev|reset|end|each|list|push|pop|shift|splice|slice|merge|map|filter|reduce|walk|flip|fill|search|diff|intersect|sum|product|reverse|unique|column|combine|chunk|pad|keys|values/],
  ['Math', /^(M_PI|abs|ceil|floor|round|sqrt|pow|intdiv|fmod|log|log2|log10|exp|sin|cos|tan|asin|acos|atan|pi|deg2rad|rad2deg|min|max|rand|mt_rand|mt_srand|srand|is_nan|is_finite|is_infinite|hypot|lcg_value|bcadd|bcsub|bcdiv|bcmul|number)/],
  ['Types & vars', /^(is_|settype|gettype|intval|floatval|strval|boolval|empty|isset|unset|var_dump|print_r|var_export|serialize|unserialize|json_|define|defined|constant|get_class|method_exists|property_exists|call_user_func|func_get_args|func_num_args|type_of|typeof)/],
  ['Time', /^(time|microtime|hrtime|sleep|usleep|sleep_ms|date|mktime|strtotime|checkdate|strftime|getdate|localtime|gmdate|exit|die)/],
  ['Filesystem & I/O', /^(file|fopen|fwrite|fread|fclose|fgets|feof|fgetc|file_get_contents|file_put_contents|unlink|rename|copy|mkdir|rmdir|is_dir|is_file|is_readable|is_writable|filesize|scandir|opendir|readdir|exec|system|shell_exec|passthru|proc_|readline|stream_|php_sapi|phpversion|php_uname|php_|getenv|putenv|memory_get|gc_|sys_|bindec|octdec|hexdec|getcwd|touch|realpath|dirname|basename|pathinfo)/],
  ['HTTP & MySQL', /^http_|parse_url|mysql_/],
  ['Crypto & Encoding', /^(md5|sha1|sha256|crc32|hash_|password_|base64_|urlencode|urldecode|rawurlencode|rawurldecode|random_bytes|random_int|crypt)/],
  ['Desktop UI', /^ui_/],
  ['Unsafe & FFI', /^(malloc|free|memcpy|memset|ffi_|heap_dump|u8_|i64_|scope_end|str_free|str_from_bytes|arr_free|object_free)/],
];

const BLOCKED_IN_SANDBOX = new Set([
  'unsafe', 'malloc', 'free', 'memcpy', 'memset', 'ffi_load', 'ffi_call', 'heap_dump',
  'shell_exec', 'exec', 'passthru', 'proc_open', 'proc_get_status', 'proc_start',
  'proc_read', 'proc_read_err', 'proc_write', 'proc_alive', 'proc_exit', 'proc_close',
  'proc_kill', 'system', 'popen', 'pcntl_exec', 'call_user_func',
  'holy_maxout_start', 'holy_challenge_start', 'thr_spawn', 'thr_parallel_map',
  'file_put_contents', 'fopen', 'fwrite', 'fclose', 'mkdir', 'rmdir', 'unlink',
  'rename', 'copy', 'touch', 'input', 'readline',
]);

function categoryOf(name) {
  for (const [cat, re] of CATS) {
    if (re.test(name)) return cat;
  }
  return 'Other';
}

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

function stripFakeEchoWrapper(code) {
  const m = code.match(/^echo\s+"(.*)";$/s);
  if (!m) return code;
  return m[1].replace(/\\"/g, '"').replace(/\\n/g, '\n');
}

function inferParamDescription(fnName, param) {
  const p = param.name.replace(/^\$/, '').toLowerCase();
  const fn = fnName.toLowerCase();

  if (fn.startsWith('atomic_')) {
    if (p === 'a' || p === 'id' || p === 'atomic') return 'Atomic integer handle created by atomic_new().';
    if (p === 'delta') return 'Signed integer amount to add atomically (use a negative value to subtract).';
    if (p === 'expect' || p === 'expected') return 'Value the atomic variable must currently hold for the swap to succeed.';
    if (p === 'set' || p === 'desired' || p === 'value' || p === 'val') return 'New integer value to store atomically.';
    if (p === 'init') return 'Initial integer value stored in the atomic variable (defaults to 0).';
  }
  if (fn.startsWith('barrier_')) {
    if (p === 'n' || p === 'count') return 'Number of threads that must arrive before the barrier releases.';
    if (p === 'b' || p === 'id' || p === 'barrier') return 'Barrier handle created by barrier_new().';
  }
  if (fn.startsWith('chan_')) {
    if (p === 'c' || p === 'ch' || p === 'id' || p === 'chan') return 'Channel handle created by chan_new().';
    if (p === 'cap' || p === 'capacity') return 'Buffer capacity (0 creates an unbuffered rendezvous channel).';
    if (p === 'v' || p === 'val' || p === 'value') return 'Value to send across the channel.';
    if (p === 'ms' || p === 'timeout') return 'Maximum time to wait in milliseconds.';
  }
  if (fn.startsWith('mutex_')) {
    if (p === 'm' || p === 'mu' || p === 'id' || p === 'mutex') return 'Mutex handle created by mutex_new().';
  }
  if (fn.startsWith('sqlite_')) {
    if (p === 'db' || p === 'handle') return 'SQLite connection handle returned by sqlite_open().';
    if (p === 'stmt') return 'Prepared statement handle returned by sqlite_prepare().';
    if (p === 'sql' || p === 'query') return 'SQL query or statement string to compile or execute.';
    if (p === 'path' || p === 'file' || p === 'filename') return 'Filesystem path to the SQLite database file (or ":memory:").';
    if (p === 'idx' || p === 'col' || p === 'index') return 'Parameter index (1-based for bind) or column index (0-based for column read).';
    if (p === 'v' || p === 'val' || p === 'value') return 'Parameter value to bind to the prepared statement.';
  }
  if (fn.startsWith('bt_')) {
    if (p === 'bt' || p === 'tree' || p === 'h' || p === 'handle') return 'Low-level B-tree handle returned by bt_open().';
    if (p === 'key' || p === 'k') return 'Integer or byte key to look up inside the B-tree.';
    if (p === 'page' || p === 'pgno') return 'SQLite page number to inspect or release.';
    if (p === 'col') return 'Zero-based column index inside the decoded record.';
    if (p === 'off' || p === 'offset') return 'Byte offset inside the B-tree payload buffer.';
    if (p === 'len' || p === 'n') return 'Number of bytes or rows to scan.';
  }
  if (fn.startsWith('sb_')) {
    if (p === 'sb' || p === 'buf' || p === 'b' || p === 'h') return 'StringBuilder handle created by sb_new().';
    if (p === 's' || p === 'str' || p === 'data' || p === 'text') return 'Text or bytes to append to the builder.';
    if (p === 'n' || p === 'v' || p === 'val') return 'Integer value to format directly into the buffer without intermediate allocations.';
    if (p === 'cap' || p === 'size') return 'Initial or target buffer capacity in bytes.';
  }
  if (fn.startsWith('iarr_')) {
    if (p === 'a' || p === 'arr' || p === 'h') return 'Native unboxed integer array handle created by iarr_new().';
    if (p === 'i' || p === 'idx' || p === 'index') return 'Zero-based element index.';
    if (p === 'v' || p === 'val' || p === 'value') return '64-bit integer value to store or compare.';
    if (p === 'n' || p === 'len' || p === 'cap' || p === 'size') return 'Number of 64-bit integer slots.';
  }
  if (fn.startsWith('ui_')) {
    if (p === 'win' || p === 'w' || p === 'parent' || p === 'id' || p === 'widget' || p === 'ctrl') return 'Window or widget handle returned by ui_window() / ui_* constructors.';
    if (p === 'x' || p === 'y') return 'Pixel coordinate relative to the parent container or screen.';
    if (p === 'width' || p === 'height' || p === 'h') return 'Widget dimension in pixels.';
    if (p === 'title' || p === 'text' || p === 'label') return 'Visible text displayed on the window or control.';
    if (p === 'cb' || p === 'fn' || p === 'handler' || p === 'callback') return 'Callback closure invoked when the UI event fires.';
    if (p === 'color' || p === 'colour' || p === 'bg' || p === 'fg') return 'Packed RGB/ARGB integer colour value.';
  }
  if (fn.startsWith('epoll_') || fn.startsWith('uring_') || fn.startsWith('stream_')) {
    if (p === 'ep' || p === 'ring' || p === 'h') return 'Event-loop or io_uring handle.';
    if (p === 'fd' || p === 'sock' || p === 'stream' || p === 'client') return 'Socket or file descriptor handle.';
    if (p === 'buf' || p === 'data' || p === 'msg' || p === 'payload') return 'Byte buffer / string to transmit or populate.';
    if (p === 'len' || p === 'n' || p === 'max' || p === 'size') return 'Maximum number of bytes or events to read/process.';
    if (p === 'ms' || p === 'timeout') return 'Poll timeout in milliseconds (0 for non-blocking, -1 to wait indefinitely).';
    if (p === 'addr' || p === 'address' || p === 'url') return 'Socket address string (for example "tcp://127.0.0.1:8080").';
    if (p === 'events' || p === 'flags' || p === 'mask') return 'Bitmask of I/O readiness events or flags.';
  }

  // Generic fallbacks by param name
  const generic = {
    a: 'First operand or handle.',
    b: 'Second operand or value.',
    x: 'Input numeric or target value.',
    y: 'Second numeric or coordinate value.',
    n: 'Integer count, size, or numeric value.',
    v: 'Input value to inspect or transform.',
    val: 'Input value.',
    value: 'Value to store, test, or convert.',
    s: 'Input string.',
    str: 'Input string.',
    string: 'Input string.',
    text: 'Input text string.',
    haystack: 'String to search inside.',
    needle: 'Substring to search for.',
    sep: 'Delimiter string.',
    separator: 'Delimiter string used to split or join items.',
    delim: 'Delimiter string.',
    arr: 'Target array.',
    array: 'Target array.',
    list: 'Input list array.',
    key: 'Key name or integer lookup key.',
    k: 'Key name or index.',
    idx: 'Zero-based index.',
    index: 'Zero-based index.',
    offset: 'Zero-based starting offset (negative counts from the end when supported).',
    len: 'Maximum length in bytes or elements.',
    length: 'Length in bytes or elements.',
    count: 'Number of items or repetitions.',
    limit: 'Maximum number of items/matches to process.',
    fn: 'Callback closure invoked for each element or event.',
    cb: 'Callback closure.',
    callback: 'Callback closure.',
    flags: 'Optional bitmask of integer flags.',
    mode: 'Operation mode or permission bitmask.',
    path: 'Filesystem path or URL route pattern.',
    file: 'Filesystem path.',
    filename: 'Path to the file.',
    url: 'Target HTTP/HTTPS URL.',
    data: 'Payload data or buffer.',
    bytes: 'Byte count or raw byte string.',
    size: 'Size in bytes or elements.',
    ms: 'Duration or timeout in milliseconds.',
    timeout: 'Maximum wait time.',
    ptr: 'Raw integer memory pointer (requires unsafe { }).',
    dst: 'Destination raw pointer or buffer.',
    src: 'Source raw pointer or buffer.',
    args: 'Additional variadic arguments forwarded to this function.',
  };
  if (generic[p]) return generic[p];
  return `Argument passed as ${param.name} (${param.type}).`;
}

function inferReturnDescription(fnName, returnType, desc) {
  const rt = (returnType || 'mixed').trim();
  const fn = fnName.toLowerCase();
  const d = String(desc || '');
  if (/returns?\s+([^.;]+)/i.test(d)) {
    const m = d.match(/returns?\s+([^.;]+)/i);
    if (m && m[1].length > 5 && m[1].length < 140) {
      return `Returns ${m[1].trim()}.`;
    }
  }
  if (fn.startsWith('is_') || fn.startsWith('has_')) {
    return `Boolean true if the check succeeds, false otherwise.`;
  }
  if (fn.startsWith('atomic_')) {
    return rt === 'bool' ? 'Boolean indicating whether the atomic operation succeeded.' : 'Integer value read or returned atomically.';
  }
  if (fn.startsWith('sqlite_')) {
    if (rt === 'int') return 'Integer handle, row count, or SQLite status code (0 typically indicates failure for handle creators).';
    if (rt === 'string') return 'String value read from SQLite.';
    if (rt === 'bool') return 'Boolean true on success, false on failure.';
  }
  if (fn.startsWith('ui_')) {
    if (rt === 'int') return 'Widget/window handle or status integer for Desktop UI calls.';
    if (rt === 'void') return 'Void; updates the UI control state directly.';
  }
  if (fn.startsWith('bt_')) {
    return `Low-level B-tree result (${rt}).`;
  }
  if (fn.startsWith('sb_')) {
    return rt === 'string' ? 'Materialized string copied from the builder buffer.' : `StringBuilder handle or byte count (${rt}).`;
  }
  if (fn.startsWith('iarr_')) {
    return `Native integer array handle or element value (${rt}).`;
  }
  if (rt === 'void') return 'No value is returned (side-effect only).';
  if (rt === 'bool') return 'Boolean true on success or match, false otherwise.';
  if (rt === 'int') return 'Integer result or status code.';
  if (rt === 'float') return 'Floating-point result.';
  if (rt === 'string') return 'Resulting string value.';
  if (rt === 'array') return 'Resulting array.';
  return `Result value of type ${rt}.`;
}

function domainBehavior(b) {
  const n = b.name.toLowerCase();
  const out = [];
  if (n.startsWith('atomic_')) {
    out.push('Part of HolyPHP\'s lock-free concurrency primitives. Atomic operations let multiple threads coordinate shared counters and flags safely without acquiring a mutex.');
  } else if (n.startsWith('barrier_')) {
    out.push('Synchronizes a fixed number of worker threads so all of them pause at barrier_wait() until the full group arrives.');
  } else if (n.startsWith('chan_')) {
    out.push('Channels provide Go-style message passing between threads. Prefer sending results through channels instead of mutating shared state across threads.');
  } else if (n.startsWith('mutex_')) {
    out.push('Provides mutual exclusion to protect a critical section shared between threads. Always unlock a mutex on every exit path to avoid deadlocks.');
  } else if (n.startsWith('thr_')) {
    out.push('Low-level OS thread primitive. For a higher-level pool, channels, and mutex wrappers, import the core "thread" package.');
  } else if (n.startsWith('sqlite_')) {
    out.push('Talks directly to the SQLite engine statically linked into HolyPHP — no external driver or extension installation is needed.');
  } else if (n.startsWith('bt_')) {
    out.push('High-performance direct B-tree page access primitive used for ultra-low-latency storage scans with minimal allocations.');
  } else if (n.startsWith('sb_')) {
    out.push('StringBuilder primitive designed for zero-overhead buffer construction in tight loops, such as HTTP response serialization.');
  } else if (n.startsWith('iarr_')) {
    out.push('Unboxed native 64-bit integer array primitive providing compact memory layout and fast indexed access outside boxed PHP arrays.');
  } else if (n.startsWith('epoll_') || n.startsWith('uring_')) {
    out.push('Linux kernel asynchronous I/O readiness primitive powering high-concurrency servers inside HolyPHP.');
  } else if (n.startsWith('stream_')) {
    out.push('Non-blocking socket and stream primitive. For higher-level HTTP servers and event loops, see the core "http", "async", and "websocket" packages.');
  } else if (n.startsWith('ui_')) {
    out.push('Native Desktop UI runtime primitive for creating windows, widgets, canvas surfaces, and event callbacks. Requires a local desktop display and is unavailable inside the browser sandbox.');
  } else if (n.startsWith('proc_')) {
    out.push('Manages child OS processes and pipes. Disabled in the online playground for security; run locally with hphp run.');
  } else if (b.category === 'Strings') {
    out.push('Operates on HolyPHP UTF-8 byte strings. Existing strings are never mutated in place — transformations return a new string.');
  } else if (b.category === 'Arrays') {
    out.push('Works with HolyPHP arrays, which serve as both ordered lists and associative key-value maps.');
  } else if (b.category === 'Math') {
    out.push('Performs standard deterministic arithmetic using native 64-bit integers or IEEE 754 double-precision floats.');
  } else if (b.category === 'Crypto & Encoding') {
    out.push('Transforms bytes for wire transport, hashing, or verification. Encoding functions (Base64, URL) are reversible and provide no confidentiality.');
  } else if (b.category === 'Regex') {
    out.push('Uses delimited regular expression patterns (e.g. "/pattern/i"). For exact literal substring checks, prefer str_contains() or str_replace().');
  } else if (b.category === 'Filesystem & I/O') {
    out.push('Interacts with the host operating system filesystem or runtime environment.');
  }
  return out;
}

function synthesizeExample(fnName, sig, params, isConstant, unsafe, runnableAllowed) {
  if (isConstant) {
    return {
      title: `Using ${fnName} with println()`,
      code: `<?php\nprintln("Status message", ${fnName});`,
      output: 'Status message',
      runnable: true,
    };
  }
  const argPlaceholders = params
    .filter((p) => !p.optional)
    .map((p) => {
      const t = (p.type || '').toLowerCase();
      if (t.includes('int')) return p.name.includes('len') || p.name.includes('n') ? '10' : '1';
      if (t.includes('float')) return '1.5';
      if (t.includes('bool')) return 'true';
      if (t.includes('array')) return '[1, 2, 3]';
      if (t.includes('closure') || t.includes('callable')) return 'fn($x) => $x';
      if (t.includes('string')) return '"example"';
      return p.name;
    })
    .join(', ');
  const callLine = `$result = ${fnName}(${argPlaceholders});`;
  const code = unsafe
    ? `<?php\nunsafe {\n    ${callLine}\n}`
    : `<?php\n${callLine}`;
  return {
    title: `Calling ${fnName}()`,
    code,
    note: unsafe
      ? 'Requires an unsafe { } block and local execution with `hphp run`.'
      : !runnableAllowed
      ? 'Requires local runtime resources (window, socket, threads, or filesystem); run locally with `hphp run`.'
      : 'Minimal call pattern — adapt arguments to match your inputs.',
    runnable: false,
  };
}

const rawBuiltins = JSON.parse(
  fs.readFileSync(path.join(REPO_ROOT, 'packages/extension/hphp/data/builtins.json'), 'utf8')
).builtins || [];

const allBuiltinNames = rawBuiltins.map((b) => b.name);

const builtinsFull = rawBuiltins.map((b) => {
  const guide = BUILTIN_GUIDES[b.name];
  const rawDesc = String(b.desc || '').replace(/\r\n/g, '\n').trim();
  const isConstant =
    /^Colour constant:/i.test(rawDesc) ||
    (/^[A-Z][A-Z0-9_]{1,}$/.test(b.name) && (!b.params || b.params.length === 0));

  let sig = String(b.sig || `${b.name}()`).trim();
  const retMatch = sig.match(/\)\s*:\s*([^)]+)$/);
  let returnType = isConstant ? 'int' : retMatch ? retMatch[1].trim() : 'mixed';
  if (isConstant) sig = `const ${b.name}: int`;

  // Clean summary & extract inline signature from desc if present (e.g. `atomic_cas($a, $expect, $set) — ...`)
  let summary = rawDesc;
  let inlineParamStr = '';
  if (!isConstant) {
    const inlineMatch = rawDesc.match(
      new RegExp(`^${b.name.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}\\s*\\(([^)]*)\\)\\s*[—–-]\\s*(.+)$`, 's')
    );
    if (inlineMatch) {
      inlineParamStr = inlineMatch[1].trim();
      summary = inlineMatch[2].trim();
      if (summary.length > 0) summary = summary[0].toUpperCase() + summary.slice(1);
    }
  }

  // Parse params (priority: raw b.params -> inline desc signature -> sig parens)
  let params = [];
  if (!isConstant) {
    if (Array.isArray(b.params) && b.params.length > 0) {
      params = b.params.map((p) => {
        const cleanName = (p.name || '').trim();
        const byRef = cleanName.startsWith('&') || Boolean(p.byRef);
        return {
          name: cleanName.replace(/^&/, ''),
          type: (p.type || 'mixed').trim(),
          description: (p.description || '').trim(),
          optional: Boolean(p.optional),
          defaultVal: p.defaultVal || '',
          byRef,
          variadic: Boolean(p.variadic),
        };
      });
    } else if (inlineParamStr) {
      params = parseParamList(inlineParamStr);
      if (sig.includes('...$args')) {
        sig = `${b.name}(${inlineParamStr}): ${returnType}`;
      }
    } else {
      const sigParen = sig.match(/\(([^)]*)\)/);
      if (sigParen && sigParen[1].trim()) {
        params = parseParamList(sigParen[1]);
      }
    }
    // Enrich missing parameter descriptions
    params = params.map((p) => ({
      ...p,
      description: p.description || inferParamDescription(b.name, p),
    }));
  }

  if (guide?.summary) summary = guide.summary;
  if (!summary) {
    summary = isConstant
      ? `Built-in runtime constant ${b.name}.`
      : `Built-in HolyPHP function ${b.name}() in the ${categoryOf(b.name)} category.`;
  }

  const returns =
    guide?.returns ||
    String(b.returns || '').trim() ||
    (isConstant
      ? 'Integer ANSI colour code constant used as the optional second argument to print(), println(), and input().'
      : inferReturnDescription(b.name, returnType, rawDesc));

  const rawEx = fixRawQuotedNewlines(String(b.example || '').replace(/\r\n/g, '\n').trim());
  const cleanedEx = b.authoredNoCode ? stripFakeEchoWrapper(rawEx) : rawEx;
  const words = cleanedEx.match(/\b[A-Za-z_][A-Za-z0-9_]*\b/g) || [];
  const cat = categoryOf(b.name);
  const blocked =
    Boolean(b.unsafe) ||
    Boolean(b.authoredNoCode) ||
    /^(ui_|stream_|mysql_|http_|https_|ffi_|proc_|socket_|sqlite_|bt_|epoll_|uring_|thr_|chan_|mutex_|atomic_|barrier_)/.test(b.name) ||
    BLOCKED_IN_SANDBOX.has(b.name.toLowerCase()) ||
    words.some((w) => BLOCKED_IN_SANDBOX.has(w.toLowerCase()));

  const examples = [];
  if (guide?.examples?.length) {
    for (const ex of guide.examples) {
      examples.push({
        title: ex.title,
        code: ex.code,
        output: ex.output || '',
        note: ex.note || '',
        runnable: ex.runnable !== false && !blocked,
      });
    }
  } else if (cleanedEx) {
    examples.push({
      title: `Using ${b.name}${isConstant ? '' : '()'}`,
      code: cleanedEx.startsWith('<?') ? cleanedEx : `<?php\n${cleanedEx}`,
      output: b.authoredNoCode ? '' : String(b.exampleOutput || '').replace(/\r\n/g, '\n').trim(),
      note: b.authoredNoCode ? 'Shown as a reference call pattern.' : '',
      runnable: !blocked,
    });
  } else {
    examples.push(synthesizeExample(b.name, sig, params, isConstant, Boolean(b.unsafe), !blocked));
  }

  const behavior = guide?.behavior?.length ? guide.behavior : domainBehavior({ name: b.name, category: cat });
  const notes = [...(guide?.notes || [])];
  if (b.unsafe && !notes.some((n) => n.toLowerCase().includes('unsafe'))) {
    notes.push('Requires an explicit unsafe { ... } block because it operates on raw handles, pointers, or unchecked memory.');
  }
  if (params.some((p) => p.byRef) && !notes.some((n) => n.toLowerCase().includes('reference'))) {
    const refs = params.filter((p) => p.byRef).map((p) => p.name).join(', ');
    notes.push(`Modifies ${refs} directly in place (passed by reference with &).`);
  }
  if (blocked && !notes.some((n) => n.toLowerCase().includes('sandbox') || n.toLowerCase().includes('playground'))) {
    notes.push('Available in local hphp binaries; disabled inside the online browser playground sandbox.');
  }

  const errors = [...(guide?.errors || [])];
  if (errors.length === 0) {
    if (/\bfalse\b/i.test(returns) || /\bfalse\b/i.test(returnType)) {
      errors.push('Returns boolean false when the operation fails or no match is found — check with strict === false.');
    } else if (/0 on failure|0 on error|-1/i.test(rawDesc)) {
      errors.push('Check the return value against 0 or -1 to detect failure before using any handle or offset.');
    } else if (/throws?\b/i.test(rawDesc)) {
      errors.push('May throw a runtime exception on invalid arguments or state.');
    }
  }

  const primaryEx = examples[0];
  return {
    name: b.name,
    sig,
    desc: summary,
    summary,
    behavior,
    notes,
    errors,
    params,
    returns,
    returnType,
    isConstant,
    examples,
    example: primaryEx.code,
    exampleOutput: primaryEx.output || '',
    seeAlso: Array.isArray(b.seeAlso) ? [...b.seeAlso] : [],
    unsafe: Boolean(b.unsafe),
    runnable: Boolean(primaryEx.runnable),
    category: cat,
    categorySlug: slugify(cat),
  };
}).sort((a, b) => a.name.localeCompare(b.name));

// Auto-populate seeAlso (up to 6 related builtins) for EVERY builtin
const byCat = new Map();
const byPrefix = new Map();
const byNameSet = new Set(allBuiltinNames);
for (const b of builtinsFull) {
  if (!byCat.has(b.category)) byCat.set(b.category, []);
  byCat.get(b.category).push(b.name);
  const pf = b.name.includes('_') ? b.name.split('_')[0] + '_' : '';
  if (pf) {
    if (!byPrefix.has(pf)) byPrefix.set(pf, []);
    byPrefix.get(pf).push(b.name);
  }
}
for (const b of builtinsFull) {
  const seen = new Set([b.name]);
  const related = [];
  const push = (n) => {
    if (!n || seen.has(n) || !byNameSet.has(n) || related.length >= 6) return;
    seen.add(n);
    related.push(n);
  };
  if (b.isConstant && b.name !== 'M_PI') {
    for (const c of ['println', 'print', 'input', 'RED', 'GREEN', 'BLUE', 'YELLOW', 'CYAN', 'MAGENTA']) push(c);
  }
  if (b.name === 'M_PI') {
    for (const c of ['pi', 'sin', 'cos', 'tan', 'round', 'deg2rad']) push(c);
  }
  for (const existing of b.seeAlso) push(existing);
  const pf = b.name.includes('_') ? b.name.split('_')[0] + '_' : '';
  if (pf && byPrefix.has(pf)) {
    for (const neighbor of byPrefix.get(pf)) push(neighbor);
  }
  for (const neighbor of byCat.get(b.category) || []) push(neighbor);
  b.seeAlso = related;
}

// Compact builtins.json for client bundles
const builtinsCompact = builtinsFull.map((b) => ({
  name: b.name,
  sig: b.sig,
  desc: b.desc,
  params: b.params.map((p) => ({
    name: p.name,
    type: p.type,
    description: p.description,
    optional: p.optional,
    variadic: p.variadic,
  })),
  returns: b.returns,
  returnType: b.returnType,
  isConstant: b.isConstant,
  unsafe: b.unsafe,
  runnable: b.runnable,
  category: b.category,
  categorySlug: b.categorySlug,
}));

fs.writeFileSync(path.join(OUT_DIR, 'builtins.json'), JSON.stringify(builtinsCompact));
fs.writeFileSync(path.join(OUT_DIR, 'builtins-full.json'), JSON.stringify(builtinsFull));
console.log(`Extracted ${builtinsFull.length} builtins (compact ${(fs.statSync(path.join(OUT_DIR, 'builtins.json')).size / 1024).toFixed(0)} KB, full ${(fs.statSync(path.join(OUT_DIR, 'builtins-full.json')).size / 1024).toFixed(0)} KB).`);

/* ---------------- 2. Packages (60 libraries, auto-parsed from real .hphp sources) ---------------- */
const LIB_DIR = path.join(REPO_ROOT, 'packages/lib');
const EXTRA_PKG_DIR = path.resolve(REPO_ROOT, '..', 'holyphp-packages', 'packages');
const TEST_POS_DIR = path.join(REPO_ROOT, 'tests/positive');
const bundledPath = path.join(LIB_DIR, 'bundled.txt');
const bundledSet = new Set(
  fs.existsSync(bundledPath)
    ? fs.readFileSync(bundledPath, 'utf8')
        .split(/\r?\n/)
        .map((l) => l.replace(/#.*/, '').trim())
        .filter(Boolean)
    : []
);

/** Strip line/block comments and quoted strings for safe brace depth counting. */
function stripCodeStringsAndComments(line, state) {
  let out = '';
  let i = 0;
  while (i < line.length) {
    if (state.inBlock) {
      const end = line.indexOf('*/', i);
      if (end === -1) return '';
      i = end + 2;
      state.inBlock = false;
      continue;
    }
    const ch = line[i];
    if (state.inStr) {
      if (ch === '\\') { i += 2; continue; }
      if (ch === state.inStr) state.inStr = null;
      i++;
      continue;
    }
    if (ch === '/' && line[i + 1] === '/') break;
    if (ch === '#') break;
    if (ch === '/' && line[i + 1] === '*') {
      const end = line.indexOf('*/', i + 2);
      if (end === -1) { state.inBlock = true; break; }
      i = end + 2;
      continue;
    }
    if (ch === '"' || ch === "'") { state.inStr = ch; i++; continue; }
    out += ch;
    i++;
  }
  return out;
}

function extractInlineComment(line) {
  let inS = false, inD = false;
  for (let i = 0; i < line.length; i++) {
    const ch = line[i];
    if (ch === '\\' && (inS || inD)) { i++; continue; }
    if (ch === "'" && !inD) inS = !inS;
    else if (ch === '"' && !inS) inD = !inD;
    else if (!inS && !inD) {
      if (ch === '/' && line[i + 1] === '/') return line.slice(i + 2).trim();
      if (ch === '/' && line[i + 1] === '*') {
        const end = line.indexOf('*/', i + 2);
        return (end === -1 ? line.slice(i + 2) : line.slice(i + 2, end)).trim();
      }
    }
  }
  return '';
}

function parseDocAbove(lines, lineIdx) {
  const doc = [];
  let i = lineIdx - 1;
  while (i >= 0 && lines[i].trim() === '') i--;
  if (i >= 0 && lines[i].trim().endsWith('*/')) {
    while (i >= 0) {
      const cleaned = lines[i].trim().replace(/^\/?\*+\/?/, '').replace(/\*+\/$/, '').trim();
      if (cleaned && !/^[-=]{3,}$/.test(cleaned) && !cleaned.startsWith('@')) doc.unshift(cleaned);
      if (lines[i].trim().startsWith('/*')) break;
      i--;
    }
    return doc.join(' ').trim();
  }
  while (i >= 0 && lines[i].trim().startsWith('//')) {
    const cleaned = lines[i].trim().replace(/^\/\/\s?/, '').trim();
    if (cleaned && !/^[-=]{3,}$/.test(cleaned)) doc.unshift(cleaned);
    i--;
  }
  return doc.join(' ').trim();
}

/** Extract top-of-file overview prose paragraphs & quickstart code snippet. */
function extractHeaderDoc(source) {
  const lines = source.replace(/\r\n/g, '\n').split('\n');
  let i = 0;
  while (i < lines.length && (lines[i].trim() === '' || /^<\?(?:hphp|php)\b/.test(lines[i].trim()))) i++;
  if (i >= lines.length) return { overviewParagraphs: [], quickstartCode: '' };

  let rawCommentLines = [];
  if (lines[i].trim().startsWith('/*')) {
    while (i < lines.length) {
      const t = lines[i];
      rawCommentLines.push(
        t.replace(/^\s*\/\*+\s?/, '').replace(/\*+\/\s*$/, '').replace(/^\s*\*\s?/, '')
      );
      if (lines[i].includes('*/')) break;
      i++;
    }
  } else if (lines[i].trim().startsWith('//')) {
    while (i < lines.length && lines[i].trim().startsWith('//')) {
      rawCommentLines.push(lines[i].replace(/^\s*\/\/\s?/, ''));
      i++;
    }
  } else {
    return { overviewParagraphs: [], quickstartCode: '' };
  }

  // Filter decorative separator lines
  const cleaned = rawCommentLines.map((l) => (/^\s*[=-]{4,}\s*$/.test(l) ? '' : l.replace(/\s+$/, '')));

  // Split prose paragraphs vs indented code snippets
  const proseLines = [];
  const codeLines = [];
  let inCode = false;
  for (const line of cleaned) {
    const t = line.trim();
    const looksIndented = /^(?: {2,}|\t)/.test(line) && t.length > 0;
    const looksCode =
      /\b(import\s+"|new\s+[A-Z]|echo\s+|println\s*\(|print\s*\(|\$[A-Za-z_][A-Za-z0-9_]*\s*=|->|function\s*\()/.test(t) ||
      /^\}\s*;?$/.test(t) ||
      /^\};$/.test(t);
    if (looksIndented && (looksCode || inCode)) {
      inCode = true;
      codeLines.push(line);
      continue;
    }
    if (inCode && t === '') {
      codeLines.push('');
      continue;
    }
    inCode = false;
    proseLines.push(line);
  }

  // Build paragraphs
  const paragraphs = [];
  let cur = [];
  for (const pl of proseLines) {
    const t = pl.trim();
    if (!t) {
      if (cur.length) { paragraphs.push(cur.join(' ')); cur = []; }
    } else {
      cur.push(t);
    }
  }
  if (cur.length) paragraphs.push(cur.join(' '));

  // Dedent quickstart code
  let quickstart = '';
  const nonEmptyCode = codeLines.filter((l) => l.trim().length > 0);
  if (nonEmptyCode.length >= 2) {
    const minIndent = Math.min(...nonEmptyCode.map((l) => (l.match(/^\s*/) || [''])[0].length));
    quickstart = codeLines
      .map((l) => (l.length >= minIndent ? l.slice(minIndent) : l))
      .join('\n')
      .replace(/^\n+|\n+$/g, '')
      .trim();
    if (quickstart && !quickstart.startsWith('<?')) quickstart = `<?php\n${quickstart}`;
  }

  return { overviewParagraphs: paragraphs, quickstartCode: quickstart };
}

function extractThrows(bodyLines) {
  const found = [];
  const seen = new Set();
  for (const bl of bodyLines) {
    const t = bl.text.trim();
    if (t.startsWith('//') || t.startsWith('/*')) continue;
    const m = t.match(/\bthrow\s+(?:new\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^;]*)\)|(["'][^"']*["']))/);
    if (!m) continue;
    let msg = '';
    if (m[1]) {
      const lit = m[2].match(/["']([^"']{3,90})["']/);
      msg = lit ? `${m[1]}: ${lit[1]}` : m[1];
    } else if (m[3]) {
      msg = m[3].slice(1, -1);
    }
    if (msg && !seen.has(msg) && found.length < 4) {
      seen.add(msg);
      found.push(msg);
    }
  }
  return found;
}

function synthesizeSymbolDoc(kind, name, params, returnType, owner = '') {
  const human = humanizeIdent(name);
  const pNames = params.map((p) => p.name);
  const rt = returnType && returnType !== 'mixed' ? returnType : '';
  if (name === '__construct') {
    return owner
      ? `Creates a new ${owner} instance${pNames.length ? ` initialized with ${pNames.join(', ')}` : ''}.`
      : 'Class constructor.';
  }
  if (name === '__toString') return `Returns a human-readable string representation of this ${owner || 'object'}.`;
  if (name.startsWith('is_') || name.startsWith('is') && /^is[A-Z]/.test(name)) {
    return `Checks whether ${pNames[0] || 'the value'} satisfies "${human.replace(/^is\s*/, '')}" and returns a bool.`;
  }
  const subject = pNames.length > 0 ? ` using ${pNames.slice(0, 3).join(', ')}${pNames.length > 3 ? ', …' : ''}` : '';
  const retClause = rt ? ` Returns ${rt}.` : '';
  if (kind === 'method' && owner) {
    return `${owner}->${name}(): performs "${human || name}"${subject}.${retClause}`;
  }
  return `Performs "${human || name}"${subject}.${retClause}`;
}

function parseHphpSymbols(source, relFile) {
  const lines = source.replace(/\r\n/g, '\n').split('\n');
  const classes = [];
  const enums = [];
  const interfaces = [];
  const functions = [];
  const constants = [];
  const imports = [];

  for (const raw of lines) {
    const im = raw.trim().match(/^import\s+["']([^"']+)["']\s*;/);
    if (im) imports.push(im[1]);
  }

  let i = 0;
  let braceDepth = 0;
  const braceState = { inBlock: false, inStr: null };

  while (i < lines.length) {
    const raw = lines[i];
    const trimmed = raw.trim();

    if (braceDepth === 0 && !braceState.inBlock && !braceState.inStr) {
      const clsMatch = trimmed.match(/^(?:(?:abstract|final)\s+)?(class|interface|enum)\s+([A-Za-z_][A-Za-z0-9_]*)(.*)$/);
      if (clsMatch) {
        const kind = clsMatch[1];
        const name = clsMatch[2];
        const rest = clsMatch[3] || '';
        const extM = rest.match(/\bextends\s+([A-Za-z_][A-Za-z0-9_]*)/);
        const impM = rest.match(/\bimplements\s+([^{]+)/);
        const extendsClass = extM ? extM[1] : '';
        const implementsList = impM ? impM[1].split(',').map((s) => s.trim()).filter(Boolean) : [];
        const doc = parseDocAbove(lines, i);
        const startLine = i + 1;

        let d = 0;
        let started = false;
        let j = i;
        const bodyLines = [];
        const innerBraceState = { inBlock: false, inStr: null };
        while (j < lines.length) {
          const ln = lines[j];
          const stripped = stripCodeStringsAndComments(ln, innerBraceState);
          for (const ch of stripped) {
            if (ch === '{') { d++; started = true; }
            else if (ch === '}') { d--; }
          }
          bodyLines.push({ line: j + 1, text: ln });
          if (started && d === 0) break;
          j++;
        }

        if (kind === 'enum') {
          const cases = [];
          const seen = new Set();
          for (let k = 1; k < bodyLines.length - 1; k++) {
            const bl = bodyLines[k];
            const t = bl.text.trim();
            if (!t || t.startsWith('//') || t.startsWith('/*') || t.startsWith('*')) continue;
            const cm = t.match(/^(?:case\s+)?([A-Za-z_][A-Za-z0-9_]*)(?:\s*=\s*([^;]+))?\s*;/);
            if (cm && !['function', 'pub', 'public', 'private', 'protected', 'const'].includes(cm[1])) {
              if (!seen.has(cm[1])) {
                seen.add(cm[1]);
                const cdoc = extractInlineComment(bl.text) || parseDocAbove(lines, bl.line - 1);
                cases.push({ name: cm[1], value: cm[2] ? cm[2].trim() : '', doc: cdoc });
              }
            }
          }
          enums.push({ name, cases, doc: doc || `Enumeration ${name} with ${cases.length} cases.`, line: startLine, file: relFile });
        } else {
          const properties = [];
          const methods = [];
          let innerDepth = 0;
          const mState = { inBlock: false, inStr: null };
          for (let k = 0; k < bodyLines.length; k++) {
            const bl = bodyLines[k];
            const t = bl.text.trim();
            if (innerDepth === 1 && !mState.inBlock && !t.startsWith('//') && !t.startsWith('/*') && !t.startsWith('*')) {
              const mm = t.match(/^(?:(pub|public|private|protected)\s+)?(?:(static)\s+)?function\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)(?:\s*:\s*([A-Za-z0-9_|?<>,\s]+?))?(?:\s*[{;]|$)/);
              if (mm) {
                const vis = mm[1] || 'pub';
                const isStatic = Boolean(mm[2]);
                const mname = mm[3];
                const rawParams = mm[4].trim();
                const retType = mm[5] ? mm[5].trim() : '';
                if (vis !== 'private') {
                  const mParams = parseParamList(rawParams);
                  // Collect method body lines for throw detection
                  let md = 0, mStarted = false;
                  const mBody = [];
                  const mbState = { inBlock: false, inStr: null };
                  for (let mk = k; mk < bodyLines.length; mk++) {
                    const ms = stripCodeStringsAndComments(bodyLines[mk].text, mbState);
                    for (const ch of ms) {
                      if (ch === '{') { md++; mStarted = true; }
                      else if (ch === '}') md--;
                    }
                    mBody.push(bodyLines[mk]);
                    if (mStarted && md === 0) break;
                    if (!mStarted && ms.includes(';')) break;
                  }
                  const mDoc = parseDocAbove(lines, bl.line - 1);
                  const isInternal = mname.startsWith('__') && !['__construct', '__destruct', '__toString'].includes(mname);
                  methods.push({
                    name: mname,
                    sig: `${mname}(${rawParams})${retType ? `: ${retType}` : ''}`,
                    vis,
                    static: isStatic,
                    params: mParams,
                    returnType: retType || 'mixed',
                    doc: mDoc || synthesizeSymbolDoc('method', mname, mParams, retType, name),
                    throws: extractThrows(mBody),
                    internal: isInternal,
                    line: bl.line,
                  });
                }
              } else {
                const pm = t.match(/^(pub|public|protected)\s+(?:(static)\s+)?(?:([A-Za-z0-9_|?<>[\]]+)\s+)?\$([A-Za-z_][A-Za-z0-9_]*)(?:\s*=\s*([^;]+))?;/);
                if (pm) {
                  const pDoc = extractInlineComment(bl.text) || parseDocAbove(lines, bl.line - 1);
                  properties.push({
                    name: `$${pm[4]}`,
                    type: pm[3] || 'mixed',
                    vis: pm[1],
                    static: Boolean(pm[2]),
                    defaultVal: pm[5] ? pm[5].trim() : '',
                    doc: pDoc,
                    line: bl.line,
                  });
                }
              }
            }
            const stripped = stripCodeStringsAndComments(bl.text, mState);
            for (const ch of stripped) {
              if (ch === '{') innerDepth++;
              else if (ch === '}') innerDepth--;
            }
          }
          // Order constructor first in methods
          methods.sort((a, b) => (a.name === '__construct' ? -1 : b.name === '__construct' ? 1 : a.line - b.line));
          if (kind === 'interface') {
            interfaces.push({
              name,
              extends: extendsClass,
              methods,
              doc: doc || `Interface defining ${methods.length} method contract${methods.length === 1 ? '' : 's'}.`,
              line: startLine,
              file: relFile,
            });
          } else {
            classes.push({
              name,
              extends: extendsClass,
              implements: implementsList,
              properties,
              methods,
              doc: doc || `Class ${name} with ${properties.length} properties and ${methods.length} methods.`,
              line: startLine,
              file: relFile,
            });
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
          const rawParams = fnMatch[2].trim();
          const retType = fnMatch[3] ? fnMatch[3].trim() : '';
          const fParams = parseParamList(rawParams);
          // Collect function body for throw detection
          let fd = 0, fStarted = false;
          const fBody = [];
          const fbState = { inBlock: false, inStr: null };
          for (let fk = i; fk < Math.min(lines.length, i + 120); fk++) {
            const fsLine = stripCodeStringsAndComments(lines[fk], fbState);
            for (const ch of fsLine) {
              if (ch === '{') { fd++; fStarted = true; }
              else if (ch === '}') fd--;
            }
            fBody.push({ line: fk + 1, text: lines[fk] });
            if (fStarted && fd === 0) break;
          }
          const fDoc = parseDocAbove(lines, i);
          const isInternal = name.includes('__');
          functions.push({
            name,
            sig: `${name}(${rawParams})${retType ? `: ${retType}` : ''}`,
            params: fParams,
            returnType: retType || 'mixed',
            doc: fDoc || synthesizeSymbolDoc('function', name, fParams, retType),
            throws: extractThrows(fBody),
            internal: isInternal,
            line: i + 1,
            file: relFile,
          });
        }
      }

      // Top-level const
      const constMatch = trimmed.match(/^const\s+([A-Z_][A-Z0-9_]*)\s*=\s*([^;]+);/);
      if (constMatch) {
        const cdoc = extractInlineComment(raw) || parseDocAbove(lines, i);
        constants.push({
          name: constMatch[1],
          value: constMatch[2].trim(),
          doc: cdoc || `Constant ${constMatch[1]}.`,
          line: i + 1,
          file: relFile,
        });
      }
    }

    const stripped = stripCodeStringsAndComments(raw, braceState);
    for (const ch of stripped) {
      if (ch === '{') braceDepth++;
      else if (ch === '}' && braceDepth > 0) braceDepth--;
    }
    i++;
  }

  return { classes, enums, interfaces, functions, constants, imports };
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

/** Extract clean titled examples from a real compiler test file. */
function extractExamplesFromTest(pkgName, filePath) {
  if (!fs.existsSync(filePath)) return [];
  const raw = fs.readFileSync(filePath, 'utf8').replace(/\r\n/g, '\n');
  const lines = raw.split('\n');
  const sections = [];
  let curTitle = '';
  let curLines = [];

  const isSectionHeader = (ln) => {
    const t = ln.trim();
    const m1 = t.match(/^\/\/\s*(?:---+|===+)\s*(.+?)\s*(?:---+|===+)\s*$/);
    if (m1) return m1[1].trim();
    const m2 = t.match(/^\/\/\s*\d+\.\s+(.+)$/);
    if (m2) return m2[1].trim();
    return '';
  };

  for (const ln of lines) {
    const header = isSectionHeader(ln);
    if (header) {
      if (curTitle && curLines.some((x) => x.trim() && !x.trim().startsWith('//'))) {
        sections.push({ title: curTitle, code: curLines.join('\n').trim() });
      }
      curTitle = header;
      curLines = [];
      continue;
    }
    if (curTitle) {
      curLines.push(ln);
    }
  }
  if (curTitle && curLines.some((x) => x.trim() && !x.trim().startsWith('//'))) {
    sections.push({ title: curTitle, code: curLines.join('\n').trim() });
  }

  const cleanTestCode = (snippet) => {
    let s = snippet.replace(/import\s+"(?:\.\.\/)+packages\/lib\/([^"\/]+)\/[^"]+";/g, 'import "$1";');
    if (!/import\s+"/.test(s)) s = `import "${pkgName}";\n\n${s}`;
    if (!s.trimStart().startsWith('<?')) s = `<?php\n${s}`;
    return s.trim();
  };

  // Pick up to 3 readable sections
  const picked = sections
    .filter((s) => s.code.split('\n').length >= 2 && s.code.split('\n').length <= 55)
    .slice(0, 3)
    .map((s, idx) => ({
      file: `${pkgName}_example_${idx + 1}.hphp`,
      title: s.title,
      note: `Adapted from tests/positive/${path.basename(filePath)}`,
      code: cleanTestCode(s.code),
    }));

  if (picked.length > 0) return picked;

  // Fallback: take the first 45 meaningful lines of the test file
  let cleanWhole = raw
    .replace(/import\s+"(?:\.\.\/)+packages\/lib\/([^"\/]+)\/[^"]+";/g, 'import "$1";')
    .trim();
  const wLines = cleanWhole.split('\n');
  const sliced = wLines.length > 48 ? wLines.slice(0, 48).join('\n') + '\n// ...' : cleanWhole;
  return [
    {
      file: `${pkgName}_usage.hphp`,
      title: `${pkgName} usage example`,
      note: `Adapted from tests/positive/${path.basename(filePath)}`,
      code: sliced.startsWith('<?') ? sliced : `<?php\n${sliced}`,
    },
  ];
}

const CURATED_PKG_EXAMPLES = {
  async: [
    {
      file: 'async_timers.hphp',
      title: 'Timers with the cooperative event loop',
      note: 'Shows after(), every(), and clean loop shutdown with stop().',
      code: `<?php\nimport "async";\n\n$loop = new Loop();\n$ticks = 0;\n\n$loop->every(250, function() use (&$loop, &$ticks) {\n    $ticks++;\n    echo "tick " . $ticks;\n    if ($ticks >= 3) {\n        $loop->stop();\n    }\n});\n\n$loop->run();`,
    },
    {
      file: 'async_tcp_server.hphp',
      title: 'Non-blocking TCP listener',
      note: 'Accepts concurrent sockets without blocking the event loop.',
      code: `<?php\nimport "async";\n\n$loop = new Loop();\n$loop->listen("tcp://127.0.0.1:8080", function($client, $addr) {\n    stream_send($client, "hello from HolyPHP\\n");\n    stream_close($client);\n});\n\n$loop->run();`,
    },
  ],
  html: [
    {
      file: 'html_parse_dom.hphp',
      title: 'Parsing HTML into a DOM tree',
      note: 'Pure HolyPHP HTML parser — no external browser engine required.',
      code: `<?php\nimport "html";\n\n$doc = html_parse("<div class='card'><h1>HolyPHP</h1><p>Native speed</p></div>");\necho $doc->tag;\necho count($doc->children);`,
    },
    {
      file: 'html_view_mount.hphp',
      title: 'Mounting styled HTML onto a desktop canvas',
      note: 'Uses HtmlView with CSS rules for layout and painting.',
      code: `<?php\nimport "html";\n\n$html = "<div class='pane'><h2>Dashboard</h2><button>Run</button></div>";\n$css = ".pane { padding: 16px; background: #181a20; } h2 { color: #f5f7fa; }";\n$view = new HtmlView($canvas);\n$view->load($html, $css);`,
    },
  ],
  mathx: [
    {
      file: 'mathx_helpers.hphp',
      title: 'Clamping and squaring integers',
      note: 'Shows clampi() and sqi() from the mathx package.',
      code: `<?php\nimport "mathx";\n\necho clampi(150, 0, 100);\necho clampi(-5, 0, 100);\necho sqi(12);`,
    },
  ],
  thread: [
    {
      file: 'thread_pool_map.hphp',
      title: 'Parallel map across a worker pool',
      note: 'Uses Pool to process work concurrently across 4 OS threads.',
      code: `<?php\nimport "thread";\n\n$pool = new Pool(4);\n$out = $pool->map(function($x) {\n    return $x * $x;\n}, [1, 2, 3, 4, 5]);\necho implode(",", $out);`,
    },
    {
      file: 'thread_channel.hphp',
      title: 'Sending values through a Channel',
      note: 'Safe Go-style communication between threads.',
      code: `<?php\nimport "thread";\n\n$ch = new Channel(0);\n$t = new Thread(function() use ($ch) {\n    $ch->send(42);\n    $ch->close();\n});\n$t->start();\n$value = $ch->recv();\n$t->join();\necho $value;`,
    },
  ],
  websocket: [
    {
      file: 'ws_echo_server.hphp',
      title: 'RFC 6455 WebSocket broadcast echo server',
      note: 'Handles HTTP upgrade handshake, framing, ping/pong, and multiple clients.',
      code: `<?php\nimport "websocket";\n\n$server = new WebSocketServer("tcp://0.0.0.0:9001");\n$server->onMessage = function(int $client, string $msg): void {\n    $server->broadcast($msg);\n};\n$server->run();`,
    },
    {
      file: 'ws_frame_codec.hphp',
      title: 'Encoding a WebSocket text frame',
      note: 'Shows the low-level ws_frame() helper.',
      code: `<?php\nimport "websocket";\n\n$frame = ws_frame("hello world");\necho strlen($frame);`,
    },
  ],
};

const PKG_CATEGORIES = {
  http: 'Web & Networking', async: 'Web & Networking', websocket: 'Web & Networking',
  router: 'Web & Networking', url: 'Web & Networking', ratelimit: 'Web & Networking',
  testing: 'Tooling & CLI', test: 'Tooling & CLI', cli: 'Tooling & CLI',
  cliargs: 'Tooling & CLI', ansi: 'Tooling & CLI', table: 'Tooling & CLI',
  logger: 'Tooling & CLI', dotenv: 'Tooling & CLI', lexer: 'Tooling & CLI',
  thread: 'Concurrency',
  holyui: 'Desktop & Markup', html: 'Desktop & Markup',
  markdown: 'Data Formats', csv: 'Data Formats', toml: 'Data Formats',
  yaml: 'Data Formats', xml: 'Data Formats', ini: 'Data Formats', envfile: 'Data Formats',
  jwt: 'Security & Encoding', totp: 'Security & Encoding', password: 'Security & Encoding',
  cipher: 'Security & Encoding', checksum: 'Security & Encoding', base32: 'Security & Encoding',
  bitset: 'Data Structures', bloom: 'Data Structures', collections: 'Data Structures',
  graph: 'Data Structures', heap: 'Data Structures', lru: 'Data Structures',
  ringbuffer: 'Data Structures', set: 'Data Structures', trie: 'Data Structures',
  str: 'Text & Strings', diff: 'Text & Strings', format: 'Text & Strings',
  fuzzy: 'Text & Strings', glob: 'Text & Strings', plural: 'Text & Strings',
  template: 'Text & Strings',
  color: 'Math, Time & IDs', cron: 'Math, Time & IDs', datetime: 'Math, Time & IDs',
  stats: 'Math, Time & IDs', uuid: 'Math, Time & IDs', mathx: 'Math, Time & IDs',
  di: 'Application Logic', event: 'Application Logic', fsm: 'Application Logic',
  retry: 'Application Logic', sanitize: 'Application Logic', semver: 'Application Logic',
  validate: 'Application Logic',
};

const testFileList = fs.existsSync(TEST_POS_DIR) ? new Set(fs.readdirSync(TEST_POS_DIR)) : new Set();

const packages = [];
const pkgEntries = [];
const seenPkgNames = new Set();
for (const baseDir of [LIB_DIR, ...(fs.existsSync(EXTRA_PKG_DIR) ? [EXTRA_PKG_DIR] : [])]) {
  for (const entry of fs.readdirSync(baseDir, { withFileTypes: true })) {
    if (!entry.isDirectory()) continue;
    const name = entry.name;
    if (name === 'ide' || seenPkgNames.has(name)) continue;
    const pkgDir = path.join(baseDir, name);
    if (!fs.existsSync(path.join(pkgDir, 'hphp.json'))) continue;
    seenPkgNames.add(name);
    pkgEntries.push({ name, pkgDir });
  }
}

for (const { name, pkgDir } of pkgEntries) {
  const manifestPath = path.join(pkgDir, 'hphp.json');

  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  const entryFile = manifest.entry || `${name}.hphp`;
  const rawFiles = listHphpFiles(pkgDir).sort((a, b) =>
    a.rel === entryFile ? -1 : b.rel === entryFile ? 1 : a.rel.localeCompare(b.rel)
  );

  const api = { classes: [], enums: [], interfaces: [], functions: [], constants: [] };
  const importSet = new Set();
  const files = [];
  let totalLines = 0;

  for (const f of rawFiles) {
    const src = fs.readFileSync(f.full, 'utf8').replace(/\r\n/g, '\n');
    const allLines = src.split('\n');
    totalLines += allLines.length;
    const maxLines = 1500;
    files.push({
      rel: f.rel,
      lines: allLines.length,
      truncated: allLines.length > maxLines,
      content: allLines.slice(0, maxLines).join('\n'),
    });

    const parsed = parseHphpSymbols(src, f.rel);
    api.classes.push(...parsed.classes);
    api.enums.push(...parsed.enums);
    api.interfaces.push(...parsed.interfaces);
    api.functions.push(...parsed.functions);
    api.constants.push(...parsed.constants);
    for (const im of parsed.imports) importSet.add(im);
  }

  const publicFunctions = api.functions.filter((f) => !f.internal);
  const internalFunctions = api.functions.filter((f) => f.internal);
  const symbolCount =
    api.classes.length +
    api.classes.reduce((n, c) => n + c.methods.length, 0) +
    api.enums.length +
    api.interfaces.length +
    publicFunctions.length +
    api.constants.length;

  const entryObj = files[0] || { content: '', lines: 0 };
  const headerDoc = extractHeaderDoc(entryObj.content);
  const overviewParagraphs = [...headerDoc.overviewParagraphs];
  if (overviewParagraphs.length === 0) {
    overviewParagraphs.push(
      manifest.description || `${name} is a first-party HolyPHP library providing utilities for ${PKG_CATEGORIES[name] || 'general programming'}.`
    );
  }
  const source = bundledSet.has(name) ? 'core' : 'official';
  if (overviewParagraphs.length === 1) {
    const parts = [];
    if (api.classes.length) parts.push(`${api.classes.length} class${api.classes.length === 1 ? '' : 'es'}`);
    if (publicFunctions.length) parts.push(`${publicFunctions.length} public function${publicFunctions.length === 1 ? '' : 's'}`);
    if (api.enums.length) parts.push(`${api.enums.length} enum${api.enums.length === 1 ? '' : 's'}`);
    if (api.constants.length) parts.push(`${api.constants.length} constant${api.constants.length === 1 ? '' : 's'}`);
    const originText = source === 'core'
      ? `Shipped directly inside the HolyPHP compiler binary — just add import "${name}"; with zero installation.`
      : `Official first-party package maintained alongside HolyPHP — install into any project with hphp install ${name}.`;
    overviewParagraphs.push(
      `${originText}${parts.length ? ` Exposes ${parts.join(', ')}.` : ''}`
    );
  }

  // Examples from header quickstart + existing examples/ + tests/positive/lib_<name>.hphp + curated
  const examples = [];
  if (headerDoc.quickstartCode) {
    examples.push({
      file: `${name}_quickstart.hphp`,
      title: 'Quickstart',
      note: `From packages/lib/${name}/${entryFile} header docs`,
      code: headerDoc.quickstartCode,
    });
  }
  const exDir = path.join(pkgDir, 'examples');
  if (fs.existsSync(exDir)) {
    for (const ef of fs.readdirSync(exDir).filter((x) => x.endsWith('.hphp')).sort()) {
      examples.push({
        file: ef,
        title: ef.replace(/^\d+-|\.hphp$/g, '').replace(/[-_]/g, ' '),
        note: `Bundled example (${ef})`,
        code: fs.readFileSync(path.join(exDir, ef), 'utf8').replace(/\r\n/g, '\n').trim(),
      });
    }
  }
  const testCandidates = [`lib_${name}.hphp`, `lib_${name.replace(/-/g, '_')}.hphp`, `${name}.hphp`];
  const matchedTest = testCandidates.find((c) => testFileList.has(c));
  if (matchedTest) {
    examples.push(...extractExamplesFromTest(name, path.join(TEST_POS_DIR, matchedTest)));
  }
  if (CURATED_PKG_EXAMPLES[name]) {
    examples.push(...CURATED_PKG_EXAMPLES[name]);
  }
  if (examples.length === 0) {
    examples.push({
      file: `${name}_quickstart.hphp`,
      title: `Importing ${name}`,
      note: 'Minimal starting snippet',
      code: `<?php\nimport "${name}";\n`,
    });
  }

  // Order functions with public first
  const quickstart = headerDoc.quickstartCode || examples[0].code;

  packages.push({
    name,
    version: manifest.version || '1.0.0',
    description: manifest.description || overviewParagraphs[0],
    overviewParagraphs,
    quickstart,
    author: manifest.author || 'HolyPHP',
    require: manifest.require || {},
    imports: [...importSet].sort(),
    entry: entryFile,
    source,
    category: PKG_CATEGORIES[name] || 'Utilities',
    symbolCount,
    internalCount: internalFunctions.length,
    fileCount: files.length,
    sourceLines: totalLines,
    files,
    api: {
      classes: api.classes,
      interfaces: api.interfaces,
      enums: api.enums,
      functions: publicFunctions,
      internalFunctions,
      constants: api.constants,
    },
    examples,
  });
}

packages.sort((a, b) => a.name.localeCompare(b.name));

const packagesSummary = packages.map((p) => ({
  name: p.name,
  version: p.version,
  description: p.description,
  source: p.source,
  category: p.category,
  symbolCount: p.symbolCount,
  classCount: p.api.classes.length,
  interfaceCount: p.api.interfaces.length,
  functionCount: p.api.functions.length,
  enumCount: p.api.enums.length,
  constantCount: p.api.constants.length,
  exampleCount: p.examples.length,
  symbolsText: [
    ...p.api.classes.flatMap((c) => [c.name, ...c.methods.map((m) => m.name), ...c.properties.map((pr) => pr.name)]),
    ...p.api.interfaces.flatMap((ifc) => [ifc.name, ...ifc.methods.map((m) => m.name)]),
    ...p.api.functions.map((f) => f.name),
    ...p.api.enums.map((e) => e.name),
    ...p.api.constants.map((c) => c.name),
  ].join(' ').toLowerCase(),
}));

fs.writeFileSync(path.join(OUT_DIR, 'packages-summary.json'), JSON.stringify(packagesSummary));
fs.writeFileSync(path.join(OUT_DIR, 'packages.json'), JSON.stringify(packages));
console.log(
  `Extracted ${packages.length} packages (${packages.reduce((s, p) => s + p.symbolCount, 0)} public symbols, ${packages.reduce((s, p) => s + p.examples.length, 0)} examples; summary ${(fs.statSync(path.join(OUT_DIR, 'packages-summary.json')).size / 1024).toFixed(0)} KB, full ${(fs.statSync(path.join(OUT_DIR, 'packages.json')).size / 1024).toFixed(0)} KB).`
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
      { lang: 'HolyPHP 2.5.0', vus: 304000, cpuPerReq: 25, note: 'PR #640 · direct io_uring + SQLite WAL (42/42 checks)', highlight: true },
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
