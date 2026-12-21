/* site.js — shared behavior: nav highlight, hphp syntax highlighting, copy buttons */

/* ---------- HolyPHP syntax highlighter ---------- */
const HPHP_TYPES = new Set(("int float bool string array mixed void own Rc").split(/\s+/));
const HPHP_LITERALS = new Set(("null true false").split(/\s+/));
const HPHP_KEYWORDS = new Set((
  "function pub private public protected return if else elseif while for foreach as break continue " +
  "switch case default match enum class extends implements interface new try catch finally " +
  "throw use fn echo print import unsafe static const this and or xor " +
  "let mut exit die global include require"
).split(/\s+/));

function hl_hphp(src) {
  let out = "",
    i = 0,
    n = src.length;
  const esc = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  while (i < n) {
    const c = src[i];
    // line comments
    if ((c === "/" && src[i + 1] === "/") || (c === "#" && src[i + 1] !== "[")) {
      let j = src.indexOf("\n", i);
      if (j < 0) j = n;
      out += '<span class="tok-com">' + esc(src.slice(i, j)) + "</span>";
      i = j;
      continue;
    }
    // block comments
    if (c === "/" && src[i + 1] === "*") {
      let j = src.indexOf("*/", i + 2);
      j = j < 0 ? n : j + 2;
      out += '<span class="tok-com">' + esc(src.slice(i, j)) + "</span>";
      i = j;
      continue;
    }
    // double-quoted strings with {$var} interpolation and escape highlighting
    if (c === '"') {
      let j = i + 1;
      let buf = '"';
      const flushStr = () => {
        if (buf) {
          out += '<span class="tok-str">' + esc(buf) + "</span>";
          buf = "";
        }
      };
      while (j < n && src[j] !== '"') {
        if (src[j] === "\\" && j + 1 < n) {
          flushStr();
          out += '<span class="tok-esc">' + esc(src.slice(j, j + 2)) + "</span>";
          j += 2;
          continue;
        }
        if (src[j] === "{" && src[j + 1] === "$") {
          let close = j + 2;
          while (close < n && src[close] !== "}" && src[close] !== '"' && src[close] !== "\n") close++;
          if (close < n && src[close] === "}") {
            flushStr();
            out += '<span class="tok-interp">' + esc(src.slice(j, close + 1)) + "</span>";
            j = close + 1;
            continue;
          }
        }
        buf += src[j];
        j++;
      }
      if (j < n && src[j] === '"') {
        buf += '"';
        j++;
      }
      flushStr();
      i = j;
      continue;
    }
    // single-quoted strings (literal — no interpolation!)
    if (c === "'") {
      let j = i + 1;
      while (j < n && src[j] !== "'") {
        if (src[j] === "\\") j++;
        j++;
      }
      j = Math.min(j + 1, n);
      out += '<span class="tok-str">' + esc(src.slice(i, j)) + "</span>";
      i = j;
      continue;
    }
    // variables
    if (c === "$") {
      let j = i + 1;
      while (j < n && /[A-Za-z0-9_]/.test(src[j])) j++;
      out += '<span class="tok-var">' + esc(src.slice(i, j)) + "</span>";
      i = j;
      continue;
    }
    // numbers
    if (/[0-9]/.test(c)) {
      let j = i;
      while (j < n && /[0-9a-fA-FxXbB._]/.test(src[j])) j++;
      out += '<span class="tok-num">' + esc(src.slice(i, j)) + "</span>";
      i = j;
      continue;
    }
    // identifiers / keywords / types / literals / functions
    if (/[A-Za-z_]/.test(c)) {
      let j = i;
      while (j < n && /[A-Za-z0-9_]/.test(src[j])) j++;
      const w = src.slice(i, j);
      let k = j;
      while (k < n && /\s/.test(src[k])) k++;
      const isCall = src[k] === "(";
      if (HPHP_TYPES.has(w)) out += '<span class="tok-type">' + w + "</span>";
      else if (HPHP_LITERALS.has(w)) out += '<span class="tok-lit">' + w + "</span>";
      else if (HPHP_KEYWORDS.has(w)) out += '<span class="tok-kw">' + w + "</span>";
      else if (isCall) out += '<span class="tok-fn">' + w + "</span>";
      else if (/^[A-Z]/.test(w)) out += '<span class="tok-cls">' + w + "</span>";
      else out += esc(w);
      i = j;
      continue;
    }
    if (/[=+\-*/.!<>?:&|%^~]/.test(c)) {
      out += '<span class="tok-op">' + esc(c) + "</span>";
      i++;
      continue;
    }
    out += esc(c);
    i++;
  }
  return out;
}

function hl_bash(src) {
  const esc = s => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  return src.split("\n").map(line => {
    const trimmed = line.trim();
    if (trimmed.startsWith("#")) return '<span class="tok-com">' + esc(line) + "</span>";
    let out = "", i = 0, n = line.length, isFirstWord = true;
    while (i < n) {
      const c = line[i];
      if (c === "#" && (i === 0 || /\s/.test(line[i - 1]))) {
        out += '<span class="tok-com">' + esc(line.slice(i)) + "</span>";
        break;
      }
      if (c === '"' || c === "'") {
        let j = i + 1;
        while (j < n && line[j] !== c) { if (line[j] === "\\") j++; j++; }
        j = Math.min(j + 1, n);
        out += '<span class="tok-str">' + esc(line.slice(i, j)) + "</span>";
        i = j; isFirstWord = false; continue;
      }
      if (/\s/.test(c)) { out += c; i++; continue; }
      let j = i;
      while (j < n && !/[\s"']/.test(line[j])) j++;
      const tok = line.slice(i, j);
      if (isFirstWord) {
        out += '<span class="tok-cmd">' + esc(tok) + "</span>";
        isFirstWord = false;
      } else if (/^-{1,2}[A-Za-z0-9_-]+/.test(tok)) {
        out += '<span class="tok-flag">' + esc(tok) + "</span>";
      } else if (tok === ">" || tok === ">>" || tok === "|" || tok === "&&") {
        out += '<span class="tok-op">' + esc(tok) + "</span>";
        if (tok === "|" || tok === "&&") isFirstWord = true;
      } else {
        out += esc(tok);
      }
      i = j;
    }
    return out;
  }).join("\n");
}

function defineHolyPhpCodeMirrorMode(CM) {
  if (!CM || typeof CM.defineMode !== "function") return;
  CM.defineMode("hphp", () => ({
    startState: () => ({ inBlockComment: false, inDoubleStr: false }),
    token(stream, state) {
      if (state.inBlockComment) {
        while (!stream.eol()) {
          if (stream.match("*/")) { state.inBlockComment = false; return "com"; }
          stream.next();
        }
        return "com";
      }
      if (state.inDoubleStr) {
        if (stream.match('"')) { state.inDoubleStr = false; return "str"; }
        if (stream.match(/^\\./)) return "esc";
        if (stream.match(/^\{\$[^}"\n]+\}/)) return "interp";
        while (!stream.eol()) {
          const ch = stream.peek();
          if (ch === '"' || ch === "\\") break;
          if (ch === "{" && stream.match(/^\{\$[^}"\n]+\}/, false)) break;
          stream.next();
        }
        return "str";
      }
      if (stream.eatSpace()) return null;
      if (stream.match("//")) { stream.skipToEnd(); return "com"; }
      if (stream.peek() === "#") {
        stream.next();
        if (stream.match("[")) return "kw";
        stream.skipToEnd();
        return "com";
      }
      if (stream.match("/*")) {
        state.inBlockComment = true;
        while (!stream.eol()) {
          if (stream.match("*/")) { state.inBlockComment = false; return "com"; }
          stream.next();
        }
        return "com";
      }
      if (stream.match('"')) {
        state.inDoubleStr = true;
        return "str";
      }
      if (stream.match("'")) {
        while (!stream.eol()) {
          const ch = stream.next();
          if (ch === "\\") { stream.next(); continue; }
          if (ch === "'") break;
        }
        return "str";
      }
      if (stream.match(/^\$[A-Za-z_][A-Za-z0-9_]*/)) return "var";
      if (stream.match(/^(?:0x[0-9a-fA-F]+|0b[01]+|[0-9]+(?:\.[0-9]+)?)/)) return "num";
      const word = stream.match(/^[A-Za-z_][A-Za-z0-9_]*/);
      if (word) {
        const w = word[0];
        if (HPHP_TYPES.has(w)) return "type";
        if (HPHP_LITERALS.has(w)) return "lit";
        if (HPHP_KEYWORDS.has(w)) return "kw";
        if (stream.match(/^[ \t]*\(/, false)) return "fn";
        if (/^[A-Z]/.test(w)) return "cls";
        return null;
      }
      if (stream.match(/^(?:===|!==|<=>|=>|->|\.\.|\+=|-=|\*=|\/=|%=|\.=|\?\?|&&|\|\||<=|>=|==|!=|\*\*|\+\+|--|[=+\-*/%!<>?:&|^~.])/)) {
        return "op";
      }
      stream.next();
      return null;
    }
  }));
}

window.hl_hphp = hl_hphp;
window.hl_bash = hl_bash;
window.defineHolyPhpCodeMirrorMode = defineHolyPhpCodeMirrorMode;

/* ---------- render on load ---------- */
document.addEventListener("DOMContentLoaded", () => {
  // highlight all <pre><code class="hphp"> and <pre><code class="bash"> blocks
  document.querySelectorAll('pre code.hphp, pre code[class="language-hphp"]').forEach(el => {
    el.innerHTML = hl_hphp(el.textContent);
  });
  document.querySelectorAll('pre code.bash, pre code[class="language-bash"]').forEach(el => {
    el.innerHTML = hl_bash(el.textContent);
  });
  document.querySelectorAll('code.hphp-inline').forEach(el => {
    el.innerHTML = hl_hphp(el.textContent);
  });

  // Wrap tables in a horizontally scrollable container so wide API reference
  // tables never push the page wider than the mobile viewport.
  document.querySelectorAll("table").forEach(tbl => {
    if (tbl.closest(".table-wrap") || tbl.closest(".CodeMirror")) return;
    const wrap = document.createElement("div");
    wrap.className = "table-wrap";
    tbl.parentNode.insertBefore(wrap, tbl);
    wrap.appendChild(tbl);
  });

  // Close the mobile docs topics drawer with Escape or backdrop/close button.
  document.addEventListener("keydown", e => {
    if (e.key !== "Escape") return;
    const docSide = document.querySelector(".doc-side.open");
    if (docSide) docSide.classList.remove("open");
  });

  // Copy only the code source. Reading pre.innerText would also copy the
  // button label and any other UI text placed inside the pre element.
  document.querySelectorAll("pre").forEach(pre => {
    if (document.body.classList.contains("playground-page") || pre.dataset.noCopy === "true" || pre.closest(".CodeMirror") || pre.querySelector(".copy-btn")) return;
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = "Copy code";
    btn.className = "copy-btn";
    btn.setAttribute("aria-label", "Copy code block");
    btn.addEventListener("click", () => {
      const code = pre.querySelector("code");
      const source = code ? code.textContent : pre.cloneNode(true).textContent;
      navigator.clipboard.writeText(source).then(() => {
        btn.textContent = "Copied";
        setTimeout(() => (btn.textContent = "Copy code"), 1400);
      }).catch(() => {
        btn.textContent = "Select and copy";
        setTimeout(() => (btn.textContent = "Copy code"), 1800);
      });
    });
    pre.style.position = "relative";
    pre.appendChild(btn);
  });

  // Guide navigation: track the current lesson and mark ordinary chapters.
  const guideSidebar = document.querySelector(".guide-sidebar");
  if (guideSidebar) {
    const lessonLinks = [...guideSidebar.querySelectorAll("[data-guide-section]")];
    const lessonSections = lessonLinks
      .map(link => document.getElementById(link.dataset.guideSection))
      .filter(Boolean);
    if (lessonSections.length) {
      const updateCurrentLesson = () => {
        const readingLine = window.innerHeight * 0.38;
        let index = 0;
        lessonSections.forEach((section, i) => {
          if (section.getBoundingClientRect().top <= readingLine) index = i;
        });
        lessonLinks.forEach((link, i) => {
          const active = i === index;
          link.classList.toggle("active", active);
          if (active) link.setAttribute("aria-current", "step");
          else link.removeAttribute("aria-current");
        });
      };
      window.addEventListener("scroll", updateCurrentLesson, { passive: true });
      window.addEventListener("resize", updateCurrentLesson);
      window.addEventListener("hashchange", () => setTimeout(updateCurrentLesson, 100));
      window.addEventListener("load", updateCurrentLesson, { once: true });
      updateCurrentLesson();
      requestAnimationFrame(() => requestAnimationFrame(updateCurrentLesson));
    } else {
      const current = guideSidebar.querySelector(`[href="${location.pathname.split("/").pop()}"]`);
      if (current) current.classList.add("active");
    }
  }

  // Reveal content as it enters view; users with reduced motion get the
  // normal static layout without transitions.
  const reduceMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  const revealItems = document.querySelectorAll(".story-card, .capability, .hub-card, .safety-panel, .cta-band, .guide-step, .development-step");
  if (!reduceMotion && "IntersectionObserver" in window) {
    const revealObserver = new IntersectionObserver(entries => {
      entries.forEach(entry => {
        if (!entry.isIntersecting) return;
        entry.target.classList.add("is-visible");
        revealObserver.unobserve(entry.target);
      });
    }, { threshold: 0.08, rootMargin: "0px 0px -36px 0px" });
    revealItems.forEach((item, index) => {
      item.classList.add("reveal-on-scroll");
      item.style.transitionDelay = `${Math.min(index % 4, 3) * 55}ms`;
      revealObserver.observe(item);
    });
  }
});
