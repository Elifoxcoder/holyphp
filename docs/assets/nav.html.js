/* Shared top navigation plus a persistent chapter rail on both learning guides. */
var NAV_BASE = (function () {
  var script = document.currentScript;
  if (script && script.src) return script.src.replace(/assets\/nav\.html\.js.*$/, "");
  var path = location.href.split("#")[0].split("?")[0];
  path = path.slice(0, path.lastIndexOf("/") + 1);
  if (/\/guide\/$/.test(path)) path = path.slice(0, -"guide/".length);
  return path;
})();

var NAV_PATH = location.pathname;
/* which top-level section the page belongs to (highlights the nav link) */
var NAV_SECTION = /\/libraries\//.test(NAV_PATH) ? "libraries"
  : /\/guide(\/|\.html)/.test(NAV_PATH) ? "tutorial"
  : /\/(docs|lang|builtins|cli|pkg)\.html$|\/builtin\//.test(NAV_PATH) ? "docs"
  : /\/(index\.html)?$/.test(NAV_PATH) ? "home" : "";
var INTERACTIVE_GUIDE = /\/guide\.html$/.test(NAV_PATH);
var BEGINNER_GUIDE = /\/guide\/(?:[^/]+\.html)?$/.test(NAV_PATH);
var GUIDE_RAIL = "";

if (INTERACTIVE_GUIDE) {
  var interactiveLessons = [
    ["step1", "Hello, World!", "Your first words & echo"],
    ["step2", "What Are Variables?", "Labeled boxes in memory"],
    ["step3", "Data Types & Math", "Numbers, text & booleans"],
    ["step4", "Making Decisions", "if / else & match"],
    ["step5", "Loops", "Repeating work with for & while"],
    ["step6", "Arrays & Maps", "Lists, indexes & foreach"],
    ["step7", "Functions", "Reusable mini-machines"],
    ["step8", "Bug-Hunter Lab", "Read errors & squash 5 bugs"],
    ["step9", "Classes & Objects", "Blueprints & behavior"],
    ["step10", "HolyPHP Superpowers", "Borrowing, safety & next steps"]
  ];
  GUIDE_RAIL = `<aside class="guide-sidebar" aria-label="Tutorial quests">
    <div class="guide-rail-heading">
      <span class="section-kicker">Interactive Tutorial</span>
      <strong>HolyPHP Quest</strong>
      <span id="railProgress">0 / ${interactiveLessons.length} quests cleared · 0 XP</span>
    </div>
    <nav class="guide-steps" aria-label="Quests">${interactiveLessons.map((item, i) => `<a class="guide-step-link" href="#${item[0]}" data-guide-section="${item[0]}"><span class="guide-step-index" data-quest-badge="${item[0]}">${String(i + 1).padStart(2, "0")}</span><span class="guide-step-copy"><b>${item[1]}</b><small>${item[2]}</small></span></a>`).join("")}</nav>
    <div class="guide-rail-foot">
      <a href="${NAV_BASE}guide/index.html">Beginner Reading Handbook →</a>
      <a href="${NAV_BASE}playground.html" target="_blank" rel="noopener" style="display:block;margin-top:6px;">Open full Playground ↗</a>
      <p>Run code right on this page, break things on purpose, and earn XP as you learn.</p>
    </div>
  </aside>`;
} else if (BEGINNER_GUIDE) {
  var beginnerChapters = [
    ["01-what-is-holyphp.html", "What is HolyPHP?"],
    ["02-installation.html", "Install the compiler"],
    ["03-hello-world.html", "Your first program"],
    ["04-using-the-playground.html", "Use the Playground"],
    ["05-what-are-variables.html", "Variables"],
    ["06-data-types.html", "Data types"],
    ["07-operators.html", "Operators"],
    ["08-input-and-output.html", "Input and output"],
    ["09-comments.html", "Comments"]
  ];
  GUIDE_RAIL = `<aside class="guide-sidebar beginner-sidebar" aria-label="Beginner guide chapters">
    <div class="guide-rail-heading"><span class="section-kicker">Beginner handbook</span><strong>Reading Chapters</strong><span>9 short chapters</span></div>
    <nav class="guide-steps" aria-label="Chapters"><a class="guide-step-link guide-overview-link" href="${NAV_BASE}guide.html"><span class="guide-step-index">▶</span><span class="guide-step-copy"><b>Interactive Tutorial</b><small>Play 10 live coding quests</small></span></a><a class="guide-step-link guide-overview-link" href="${NAV_BASE}guide/index.html"><span class="guide-step-index">↗</span><span class="guide-step-copy"><b>Handbook overview</b><small>See all chapters</small></span></a>${beginnerChapters.map((item, i) => `<a class="guide-step-link${NAV_PATH.endsWith(item[0]) ? " active" : ""}" href="${NAV_BASE}guide/${item[0]}"><span class="guide-step-index">${String(i + 1).padStart(2, "0")}</span><span class="guide-step-copy"><b>${item[1]}</b><small>Chapter ${i + 1}</small></span></a>`).join("")}</nav>
    <div class="guide-rail-foot"><a href="${NAV_BASE}guide.html">Play Interactive Tutorial →</a><p>Learn a concept, try the live editor, and squash beginner bugs.</p></div>
  </aside>`;
}

document.write(`
<header class="site-header">
  <div class="site-nav">
    <a class="site-brand" href="${NAV_BASE}index.html" aria-label="HolyPHP home"><span class="brand-mark">H</span><span>Holy<span>PHP</span></span></a>
    <button class="nav-burger" id="nav-burger" aria-label="Open navigation" aria-expanded="false" aria-controls="site-links"><span></span><span></span></button>
    <nav class="site-links" id="site-links" aria-label="Main navigation">
      <a href="${NAV_BASE}index.html"${NAV_SECTION === "home" ? ' class="active"' : ""}>Overview</a>
      <a href="${NAV_BASE}guide.html"${NAV_SECTION === "tutorial" ? ' class="active"' : ""}>Tutorial</a>
      <a href="${NAV_BASE}docs.html"${NAV_SECTION === "docs" ? ' class="active"' : ""}>Documentation</a>
      <a href="${NAV_BASE}libraries/"${NAV_SECTION === "libraries" ? ' class="active"' : ""}>Libraries</a>
      <a href="${NAV_BASE}playground.html" target="_blank" rel="noopener">Playground <span aria-hidden="true">↗</span></a>
      <a class="github-link" href="https://github.com/Elifoxcoder/holyphp" target="_blank" rel="noopener">GitHub <span aria-hidden="true">↗</span></a>
    </nav>
    <button class="theme-toggle" type="button" data-theme-toggle aria-label="Switch to dark mode"><span class="theme-toggle-icon" aria-hidden="true">☾</span><span class="theme-toggle-label" data-theme-label>Dark mode</span></button>
  </div>
</header>
${GUIDE_RAIL}
<script>
(function() {
  if (document.querySelector('.guide-sidebar')) document.body.classList.add('has-guide-sidebar');
  var button = document.getElementById('nav-burger');
  var links = document.getElementById('site-links');
  if (!button || !links) return;
  function setOpen(open) {
    button.setAttribute('aria-expanded', open ? 'true' : 'false');
    button.setAttribute('aria-label', open ? 'Close navigation' : 'Open navigation');
    links.classList.toggle('is-open', open);
    document.body.classList.toggle('nav-lock', open);   /* fullscreen menu: no page scroll */
  }
  button.addEventListener('click', function() {
    setOpen(button.getAttribute('aria-expanded') !== 'true');
  });
  links.addEventListener('click', function(event) {
    if (event.target.closest('a')) setOpen(false);
  });
  document.addEventListener('keydown', function(event) {
    if (event.key === 'Escape' && links.classList.contains('is-open')) { setOpen(false); button.focus(); }
  });
  window.addEventListener('resize', function() {
    if (window.innerWidth > 900 && links.classList.contains('is-open')) setOpen(false);
  });
})();
</script>
`);
