import type { Lesson } from './types';

export const unit05: Lesson[] = [
  {
    unitSlug: '05-data-classes',
    unitNum: 5,
    unitTitle: 'Data Structures & Classes',
    unitSummary:
      'Parse strings and regex patterns, transform collections with pipelines, and model domain state with typed classes, interfaces, enums, and exceptions.',
    slug: '01-strings-and-regex',
    lessonNum: 1,
    title: 'Strings and Regex',
    summary:
      'Clean text, split and join tokens, and extract structured matches with preg_match_all without hitting PHP truthiness traps.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Strings are byte sequences with value semantics',
        paragraphs: [
          'Double-quoted strings interpolate variables (`"hi {$name}"`) and escape sequences (`\n`, `\t`), while single-quoted strings stay literal. Standard helpers like `trim`, `strtolower`, `str_replace`, `explode`, `implode`, and `substr` return a new string or array without mutating the input.',
          'Because HolyPHP keeps `if` conditions strictly boolean, functions that return an integer offset or `false` on miss — like `strpos` and `preg_match` — must be compared explicitly with `!== false`.'
        ],
        bullets: [
          '`trim($s)` strips leading and trailing whitespace (single argument in HolyPHP 2.4.0).',
          '`strpos($haystack, $needle) !== false` checks substring presence safely, even at index `0`.',
          '`explode($sep, $s)` and `implode($sep, $parts)` convert cleanly between strings and lists.'
        ],
        codeNote:
          'Never write `if (strpos($s, "a"))` — index `0` is not a `bool` in HolyPHP, and the compiler rejects non-boolean conditions.'
      },
      {
        heading: 'Pattern-ordered matches with preg_match_all',
        paragraphs: [
          '`preg_match_all($pattern, $subject, $matches)` returns the total match count and populates `$matches` in pattern order. Full matches live in `$matches[0]`, and capture group `n` lives in `$matches[n]`.',
          'Start with `$matches = [];` before calling `preg_match_all`, then check the returned count or iterate over `$matches[0]` directly.'
        ],
        bullets: [
          '`$matches[0]` holds every full match (`["#api", "#v2"]`).',
          '`$matches[1]` holds the first capture group across all matches (`["api", "v2"]`).',
          'In HolyPHP 2.4.0, `preg_match_all` always fills pattern-ordered arrays (`$all[0]`), not row-ordered pairs.'
        ]
      }
    ],
    comparisons: {
      holyphp: `<?php
$text = "ship #api and #cli today";
$matches = [];
$count = preg_match_all("/#([a-z0-9]+)/", $text, $matches);
if ($count > 0 && strpos($text, "api") !== false) {
    println(implode(", ", $matches[1]));
}`,
      python: `import re

text = "ship #api and #cli today"
tags = re.findall(r"#([a-z0-9]+)", text)
if tags and "api" in text:
    print(", ".join(tags))`,
      php: `<?php
$text = "ship #api and #cli today";
preg_match_all("/#([a-z0-9]+)/", $text, $matches);
if ($matches[1] && strpos($text, "api") !== false) {
    echo implode(", ", $matches[1]), "\\n";
}`,
      note: 'HolyPHP keeps PHP regex syntax and `strpos`, but enforces `bool` conditions (`!== false`, `> 0`) at compile time.'
    },
    exercise: {
      id: 'u05-l01',
      filename: 'slug_and_tags.hphp',
      goal: 'Normalize `$title` into a lowercase hyphenated slug and print all `#tag` names (without `#`) extracted with `preg_match_all`.',
      starterCode: `<?php
$title = "  Release Notes  ";
$note = "Shipped #compiler and #docs updates";

// TODO: trim, lowercase, and replace spaces with "-"
$slug = $title;

// TODO: capture tag names with "/#([a-z0-9]+)/" into $matches
$tags = [];

println("slug={$slug}");
println("tags=" . implode(",", $tags));
`,
      solutionCode: `<?php
$title = "  Release Notes  ";
$note = "Shipped #compiler and #docs updates";

$slug = str_replace(" ", "-", strtolower(trim($title)));

$matches = [];
$n = preg_match_all("/#([a-z0-9]+)/", $note, $matches);
$tags = $n > 0 ? $matches[1] : [];

println("slug={$slug}");
println("tags=" . implode(",", $tags));
`,
      expectedOutput: 'slug=release-notes\ntags=compiler,docs',
      sampleOutput: 'slug=  Release Notes  \ntags=',
      hint: 'Chain `str_replace(" ", "-", strtolower(trim($title)))`, then call `preg_match_all("/#([a-z0-9]+)/", $note, $matches)` and use `$matches[1]` when `$n > 0`.'
    },
    quiz: {
      id: 'u05-q1',
      question: 'After calling `preg_match_all("/#[a-z]+/", "a #one b #two", $all)` in HolyPHP 2.4.0, where is the list of full matches?',
      options: [
        'In `$all[0]` as `["#one", "#two"]`',
        'In `$all[0][0]` and `$all[1][0]` as row-ordered pairs',
        'Returned directly as the function return value'
      ],
      answer: 0,
      explanation: '`preg_match_all` returns the integer match count and writes pattern-ordered matches into `$all`, so `$all[0]` holds every full match.'
    }
  },
  {
    unitSlug: '05-data-classes',
    unitNum: 5,
    unitTitle: 'Data Structures & Classes',
    unitSummary:
      'Parse strings and regex patterns, transform collections with pipelines, and model domain state with typed classes, interfaces, enums, and exceptions.',
    slug: '02-arrays-and-pipelines',
    lessonNum: 2,
    title: 'Arrays and Pipelines',
    summary:
      'Use lists and associative maps cleanly, compose filter/map/reduce pipelines, and avoid key-reindexing and missing-key surprises.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Lists, maps, and copy-on-write values',
        paragraphs: [
          'HolyPHP uses arrays for both ordered lists (`[10, 20, 30]`) and string-keyed maps (`["host" => "localhost", "port" => 8080]`). Arrays follow copy-on-write semantics: passing an array into a function does not copy elements unless the callee mutates its copy.',
          'Always check optional map keys with `isset($map[$key])` or `array_key_exists($key, $map)` rather than relying on `??`. On typed maps in HolyPHP 2.4.0, reading a missing key can evaluate to a default scalar (such as `""`) instead of `null`.'
        ],
        bullets: [
          'Append to a list with `$items[] = $value;` or `array_push($items, $value);`.',
          'Check map membership with `array_key_exists("port", $cfg)`.',
          'Use `sort($list)` to sort in place when you want ascending order.'
        ]
      },
      {
        heading: 'Transform data with filter, map, and reduce',
        paragraphs: [
          'Instead of hand-writing accumulator loops with mutable counters, chain `array_filter`, `array_map`, and `array_reduce` with short arrow functions (`fn($x) => ...`). Each stage describes one transformation.',
          'In HolyPHP 2.4.0, `array_filter` re-indexes its output to `0, 1, 2, ...` automatically. That makes the filtered result immediately safe to index by `$filtered[0]` without calling `array_values`.'
        ],
        bullets: [
          '`array_filter($xs, fn($x) => $x >= 60)` keeps matching items and packs them from index `0`.',
          '`array_map(fn($x) => $x * 2, $xs)` transforms every item one-to-one.',
          '`array_reduce($xs, fn($acc, $x) => $acc + $x, 0)` folds a list into a single summary value.'
        ],
        codeNote:
          'Remember the argument order: `array_filter($arr, $fn)` takes the array first, while `array_map($fn, $arr)` takes the callback first.'
      }
    ],
    comparisons: {
      holyphp: `<?php
$scores = [45, 72, 88, 59, 95];
$passing = array_filter($scores, fn(int $s): bool => $s >= 60);
$total = array_reduce($passing, fn(int $acc, int $s): int => $acc + $s, 0);
println("first={$passing[0]} total={$total}");`,
      python: `scores = [45, 72, 88, 59, 95]
passing = [s for s in scores if s >= 60]
print(f"first={passing[0]} total={sum(passing)}")`,
      php: `<?php
$scores = [45, 72, 88, 59, 95];
$passing = array_values(array_filter($scores, fn($s) => $s >= 60));
$total = array_reduce($passing, fn($acc, $s) => $acc + $s, 0);
echo "first={$passing[0]} total={$total}\\n";`,
      note: 'HolyPHP re-indexes `array_filter` results from `0`, so `$passing[0]` works directly without wrapping in `array_values()`.'
    },
    exercise: {
      id: 'u05-l02',
      filename: 'score_pipeline.hphp',
      goal: 'Filter scores `>= 70`, add a 5-point bonus to each passing score (capped at 100), and print the count, first score, and rounded-down integer average.',
      starterCode: `<?php
$raw = [52, 70, 98, 64, 82, 91];

// TODO: keep only scores >= 70
$passing = $raw;

// TODO: add 5 to each passing score, capped at 100
$boosted = $passing;

// TODO: compute sum with array_reduce
$sum = 0;
$count = count($boosted);
$avg = $count > 0 ? intval($sum / $count) : 0;

println("count={$count} first={$boosted[0]} avg={$avg}");
`,
      solutionCode: `<?php
$raw = [52, 70, 98, 64, 82, 91];

$passing = array_filter($raw, fn(int $s): bool => $s >= 70);
$boosted = array_map(function(int $s): int {
    $next = $s + 5;
    return $next > 100 ? 100 : $next;
}, $passing);

$sum = array_reduce($boosted, fn(int $acc, int $s): int => $acc + $s, 0);
$count = count($boosted);
$avg = $count > 0 ? intval($sum / $count) : 0;

println("count={$count} first={$boosted[0]} avg={$avg}");
`,
      expectedOutput: 'count=4 first=75 avg=89',
      sampleOutput: 'count=6 first=52 avg=0',
      hint: 'Use `array_filter($raw, fn(int $s): bool => $s >= 70)`, `array_map` to add 5 (capping at 100), and `array_reduce($boosted, fn(int $acc, int $s): int => $acc + $s, 0)`.'
    },
    quiz: {
      id: 'u05-q2',
      question: 'Which statement is true about `array_filter` in HolyPHP 2.4.0?',
      options: [
        'It mutates the original array in place',
        'It returns a re-indexed array starting at key `0`',
        'It takes the callback as its first argument'
      ],
      answer: 1,
      explanation: 'In HolyPHP 2.4.0, `array_filter($arr, $fn)` returns a new re-indexed array starting at `0`, so `$result[0]` always references the first kept item.'
    }
  },
  {
    unitSlug: '05-data-classes',
    unitNum: 5,
    unitTitle: 'Data Structures & Classes',
    unitSummary:
      'Parse strings and regex patterns, transform collections with pipelines, and model domain state with typed classes, interfaces, enums, and exceptions.',
    slug: '03-classes-and-interfaces',
    lessonNum: 3,
    title: 'Classes and Interfaces',
    summary:
      'Encapsulate state with typed properties and visibility modifiers, and share behavior cleanly through interface contracts.',
    duration: '9 min',
    explanation: [
      {
        heading: 'Typed classes with explicit visibility',
        paragraphs: [
          'A class bundles related state and the operations allowed to mutate it. HolyPHP uses `pub` (or `public`) for public members and `private` for internal members, and every property carries a static type (and usually a default value).',
          'Keep invariants inside methods rather than exposing raw state. If a balance cannot go negative, make `$balance` `private` and validate every withdrawal inside `withdraw()`.'
        ],
        bullets: [
          '`pub string $label = "";` exposes a readable and writable field.',
          '`private int $balance = 0;` restricts access to methods on the class.',
          '`pub function __construct(...)` initializes the instance when `new` runs.'
        ]
      },
      {
        heading: 'Compose behavior with interfaces',
        paragraphs: [
          'An `interface` defines a contract of method signatures without storing data. Any class declaring `implements Formatter` guarantees it provides those methods, so helper functions can accept the interface type instead of a concrete class.',
          'Prefer small, focused interfaces over deep inheritance trees. Two unrelated classes can satisfy the same contract with zero coupling between them.'
        ],
        bullets: [
          'Declare method signatures only: `pub function format(string $msg): string;`.',
          'Implement multiple contracts if needed: `class A implements X, Y`.',
          'Accept `Formatter $f` in functions to decouple callers from specific implementations.'
        ]
      }
    ],
    comparisons: {
      holyphp: `<?php
interface Formatter {
    pub function format(string $msg): string;
}

class UpperFormatter implements Formatter {
    pub function format(string $msg): string {
        return strtoupper($msg);
    }
}`,
      python: `from typing import Protocol

class Formatter(Protocol):
    def format(self, msg: str) -> str: ...

class UpperFormatter:
    def format(self, msg: str) -> str:
        return msg.upper()`,
      php: `<?php
interface Formatter {
    public function format(string $msg): string;
}

class UpperFormatter implements Formatter {
    public function format(string $msg): string {
        return strtoupper($msg);
    }
}`,
      note: 'HolyPHP supports concise `pub` (alongside `public`) and `private` modifiers while enforcing interface contracts at compile time.'
    },
    exercise: {
      id: 'u05-l03',
      filename: 'price_rules.hphp',
      goal: 'Implement `FlatDiscount` and `PercentDiscount` satisfying `PriceRule`, then apply both inside `apply_rule(PriceRule $rule, int $cents): int`.',
      starterCode: `<?php
interface PriceRule {
    pub function apply(int $cents): int;
}

class FlatDiscount implements PriceRule {
    private int $off = 0;

    pub function __construct(int $off) {
        $this->off = $off;
    }

    pub function apply(int $cents): int {
        // TODO: subtract $this->off, never go below 0
        return $cents;
    }
}

class PercentDiscount implements PriceRule {
    private int $pct = 0;

    pub function __construct(int $pct) {
        $this->pct = $pct;
    }

    pub function apply(int $cents): int {
        // TODO: subtract $this->pct percent (integer division)
        return $cents;
    }
}

function apply_rule(PriceRule $rule, int $cents): int {
    return $rule->apply($cents);
}

$flat = new FlatDiscount(300);
$pct = new PercentDiscount(10);
println("flat=" . apply_rule($flat, 1000) . " pct=" . apply_rule($pct, 1000));
`,
      solutionCode: `<?php
interface PriceRule {
    pub function apply(int $cents): int;
}

class FlatDiscount implements PriceRule {
    private int $off = 0;

    pub function __construct(int $off) {
        $this->off = $off;
    }

    pub function apply(int $cents): int {
        $next = $cents - $this->off;
        return $next < 0 ? 0 : $next;
    }
}

class PercentDiscount implements PriceRule {
    private int $pct = 0;

    pub function __construct(int $pct) {
        $this->pct = $pct;
    }

    pub function apply(int $cents): int {
        $drop = intval(($cents * $this->pct) / 100);
        $next = $cents - $drop;
        return $next < 0 ? 0 : $next;
    }
}

function apply_rule(PriceRule $rule, int $cents): int {
    return $rule->apply($cents);
}

$flat = new FlatDiscount(300);
$pct = new PercentDiscount(10);
println("flat=" . apply_rule($flat, 1000) . " pct=" . apply_rule($pct, 1000));
`,
      expectedOutput: 'flat=700 pct=900',
      sampleOutput: 'flat=1000 pct=1000',
      hint: 'In `FlatDiscount::apply`, return `$cents - $this->off` clamped at `0`. In `PercentDiscount::apply`, compute `$drop = intval(($cents * $this->pct) / 100)` and subtract it from `$cents`.'
    },
    quiz: {
      id: 'u05-q3',
      question: 'What is the advantage of typing a parameter as `PriceRule $rule` instead of `FlatDiscount $rule`?',
      options: [
        'It skips type-checking at compile time',
        'Any class implementing `PriceRule` can be passed to the same function',
        'It automatically persists the object to disk'
      ],
      answer: 1,
      explanation: 'Programming against an interface decouples the function from any single concrete class while keeping full static type checking.'
    }
  },
  {
    unitSlug: '05-data-classes',
    unitNum: 5,
    unitTitle: 'Data Structures & Classes',
    unitSummary:
      'Parse strings and regex patterns, transform collections with pipelines, and model domain state with typed classes, interfaces, enums, and exceptions.',
    slug: '04-enums-and-errors',
    lessonNum: 4,
    title: 'Enums and Errors',
    summary:
      'Represent finite states with enums and match expressions, and handle failures cleanly with throw and single-catch try blocks.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Finite states with enum and match',
        paragraphs: [
          'Use an `enum` whenever a value can only be one of a fixed set of states — like `Pending`, `Paid`, and `Shipped`. Pairing an `enum` with `match` keeps state transitions readable and eliminates typos from magic strings.',
          'Note a HolyPHP 2.4.0 detail: enum variants cast to sequential integers (`0, 1, 2, ...`), even if you attach explicit initializer values. Always compare against the enum case itself (`OrderState::Paid`) rather than assuming a custom backing number.'
        ],
        bullets: [
          'Access variants with `OrderState::Pending`.',
          'Map variants to labels or fees using `match ($state) { ... }`.',
          'Prefer enums over arbitrary strings for closed sets of domain states.'
        ]
      },
      {
        heading: 'Explicit error handling with try and a single catch',
        paragraphs: [
          'When a function cannot fulfill its contract — such as parsing a non-positive quantity — signal the failure with `throw "reason";` (or an exception object). Callers wrap fallible calls in `try { ... } catch ($e) { ... }`.',
          'In HolyPHP 2.4.0, always use **one** `catch` block per `try`. If you need to distinguish error kinds, inspect the caught value inside that single `catch` block.'
        ],
        bullets: [
          'Fail fast with `throw "quantity must be positive";` before corrupting state.',
          'Keep one `catch (mixed $e)` block per `try` statement.',
          'Handle expected invalid inputs at the boundary so inner logic stays simple.'
        ],
        codeNote:
          'Do not attach multiple `catch` blocks to one `try` in HolyPHP 2.4.0 — consolidate handling into a single `catch` block.'
      }
    ],
    comparisons: {
      holyphp: `<?php
enum Mode {
    Fast;
    Safe;
}

function label(Mode $m): string {
    return match ($m) {
        Mode::Fast => "fast",
        Mode::Safe => "safe",
    };
}

try {
    println(label(Mode::Safe));
} catch (mixed $e) {
    println("err: " . strval($e));
}`,
      python: `from enum import Enum

class Mode(Enum):
    FAST = 0
    SAFE = 1

def label(m: Mode) -> str:
    match m:
        case Mode.FAST: return "fast"
        case Mode.SAFE: return "safe"

try:
    print(label(Mode.SAFE))
except Exception as e:
    print(f"err: {e}")`,
      note: 'HolyPHP combines typed `enum` cases and expression-based `match` with a single `catch` block per `try`.'
    },
    exercise: {
      id: 'u05-l04',
      filename: 'safe_parse.hphp',
      goal: 'Map `OrderState` to lowercase labels with `match`, throw when `parse_qty` receives a value `<= 0`, and catch the error in a single `catch` block.',
      starterCode: `<?php
enum OrderState {
    Pending;
    Paid;
    Cancelled;
}

function state_label(OrderState $state): string {
    // TODO: return "pending", "paid", or "cancelled" using match
    return "";
}

function parse_qty(int $n): int {
    // TODO: throw "invalid qty" when $n <= 0
    return $n;
}

println("state=" . state_label(OrderState::Paid));
try {
    $q = parse_qty(0);
    println("qty={$q}");
} catch (mixed $e) {
    println("caught=" . strval($e));
}
`,
      solutionCode: `<?php
enum OrderState {
    Pending;
    Paid;
    Cancelled;
}

function state_label(OrderState $state): string {
    return match ($state) {
        OrderState::Pending => "pending",
        OrderState::Paid => "paid",
        OrderState::Cancelled => "cancelled",
    };
}

function parse_qty(int $n): int {
    if ($n <= 0) {
        throw "invalid qty";
    }
    return $n;
}

println("state=" . state_label(OrderState::Paid));
try {
    $q = parse_qty(0);
    println("qty={$q}");
} catch (mixed $e) {
    println("caught=" . strval($e));
}
`,
      expectedOutput: 'state=paid\ncaught=invalid qty',
      sampleOutput: 'state=\nqty=0',
      hint: 'Use `match ($state)` to map each `OrderState` variant to its label, and check `if ($n <= 0) { throw "invalid qty"; }` inside `parse_qty`.'
    },
    quiz: {
      id: 'u05-q4',
      question: 'How should you structure `try`/`catch` in HolyPHP 2.4.0 when a block might throw different errors?',
      options: [
        'Use a single `catch` block per `try` and branch inside it',
        'Attach three separate `catch` blocks to the same `try`',
        'Omit `catch` and return `false` automatically'
      ],
      answer: 0,
      explanation: 'HolyPHP 2.4.0 handles one `catch` block reliably per `try`; if you need different recovery logic, inspect the caught error inside that single block.'
    }
  }
];
