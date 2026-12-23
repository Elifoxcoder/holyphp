import type { Lesson } from './types';

export const unit03: Lesson[] = [
  {
    unitSlug: '03-functions',
    unitNum: 3,
    unitTitle: 'Functions & Scope',
    unitSummary:
      'Write typed functions, default and nullable parameters, closures with explicit scope capture, and recursive or higher-order helpers.',
    slug: '01-typed-functions',
    lessonNum: 1,
    title: 'Typed Functions',
    summary:
      'Define strict input and return contracts so the compiler catches mismatched arguments and missing returns before your binary runs.',
    duration: '7 min',
    explanation: [
      {
        heading: 'Functions as checked contracts',
        paragraphs: [
          'In HolyPHP, a function signature is enforced at compile time. Parameter types, parameter count, and the return type form a contract between the function body and every call site.',
          'When a function only performs side effects such as printing, declare its return type as void. When it computes a value, every code path must return a matching type.',
        ],
        bullets: [
          'Annotate every parameter with a type: int $w, int $h, string $label.',
          'Declare the return type after a colon: : int, : string, : bool, or : void.',
          'The compiler rejects wrong argument counts and mismatched types before generating machine code.',
        ],
        codeNote:
          'Unlike dynamic PHP where type errors wait until a branch executes, HolyPHP checks every call site ahead of time.',
      },
      {
        heading: 'Keep calculations separate from output',
        paragraphs: [
          'Returning a value instead of echoing inside a helper makes the function reusable across tests, formatters, and later calculations.',
          'Pair small pure helpers with a thin caller that formats and prints the final result.',
        ],
        bullets: [
          'Compute in typed functions (rectangle_area, perimeter) and print at the boundary.',
          'Keep names specific to what the function returns so call sites read without comments.',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
function rectangle_area(int $w, int $h): int {
    return $w * $h;
}

echo rectangle_area(6, 4) . "\\n";`,
      python: `def rectangle_area(w: int, h: int) -> int:
    return w * h

print(rectangle_area(6, 4))`,
      php: `<?php
function rectangle_area(int $w, int $h): int {
    return $w * $h;
}

echo rectangle_area(6, 4) . "\\n";`,
      note: 'HolyPHP matches PHP function syntax, except type annotations are mandatory for native codegen and always checked ahead of time rather than at runtime.',
    },
    exercise: {
      id: 'u03-l01',
      filename: 'area.hphp',
      goal: 'Fix rectangle_area so it multiplies width by height instead of adding them, then print the area of a 6 by 4 rectangle as "area: 24".',
      starterCode: `<?php
function rectangle_area(int $w, int $h): int {
    return $w + $h;
}

function show_area(int $w, int $h): void {
    $area = rectangle_area($w, $h);
    echo "area: " . $area . "\\n";
}

show_area(6, 4);`,
      solutionCode: `<?php
function rectangle_area(int $w, int $h): int {
    return $w * $h;
}

function show_area(int $w, int $h): void {
    $area = rectangle_area($w, $h);
    echo "area: " . $area . "\\n";
}

show_area(6, 4);`,
      expectedOutput: 'area: 24',
      sampleOutput: 'area: 10',
      hint: 'Change $w + $h inside rectangle_area to $w * $h.',
    },
    quiz: {
      id: 'u03-q1',
      question: 'Which return type declares a HolyPHP function that prints output and returns no value?',
      options: ['void', 'none', 'empty'],
      answer: 0,
      explanation: 'Use : void for side-effect-only functions that do not return a value.',
    },
  },
  {
    unitSlug: '03-functions',
    unitNum: 3,
    unitTitle: 'Functions & Scope',
    unitSummary:
      'Write typed functions, default and nullable parameters, closures with explicit scope capture, and recursive or higher-order helpers.',
    slug: '02-defaults-and-returns',
    lessonNum: 2,
    title: 'Defaults & Nullable Returns',
    summary:
      'Keep call sites concise with trailing default parameters and represent optional values explicitly with nullable ?T types.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Optional parameters with defaults',
        paragraphs: [
          'Default values let a function stay simple for the common case while allowing callers to override behavior when needed. Defaults belong on trailing parameters after all required ones.',
          'Each default must match its parameter type, so string $prefix = "#" and bool $upper = false are both checked at compile time.',
        ],
        bullets: [
          'Place required parameters first and parameters with defaults at the end.',
          'Callers can omit trailing defaults or pass all arguments in order.',
          'Avoid relying on unannotated variadic parameters; pass an explicit array instead when the count varies.',
        ],
      },
      {
        heading: 'Explicit absence with nullable types',
        paragraphs: [
          'Instead of returning magic values like "" or -1 to mean "not found", prefix the type with ? — such as ?string or ?int. Callers must check for null before treating the value as present.',
          'Early returns keep nullable handling flat: handle the !== null or === null branch first and leave the main path unindented.',
        ],
        bullets: [
          '?string accepts either a string or null.',
          'Check $value !== null before passing a nullable value to code expecting string.',
          'Early return guards prevent deeply nested if/else chains.',
        ],
        codeNote:
          'When you guard with if ($custom !== null) { return $custom; }, the rest of the function knows no custom value was provided.',
      },
    ],
    comparisons: {
      holyphp: `<?php
function nickname(?string $custom = null): string {
    if ($custom !== null) {
        return $custom;
    }
    return "guest";
}`,
      python: `def nickname(custom: str | None = None) -> str:
    if custom is not None:
        return custom
    return "guest"`,
      php: `<?php
function nickname(?string $custom = null): string {
    return $custom ?? "guest";
}`,
      note: 'Prefix any type with ? to allow null explicitly. Early null checks make control flow clear and satisfy strict compile-time narrowing.',
    },
    exercise: {
      id: 'u03-l02',
      filename: 'format_tag.hphp',
      goal: 'Complete format_tag so $upper converts $name with strtoupper(), and finish nickname() so null returns "guest". Print "@HOLYPHP" and "guest".',
      starterCode: `<?php
function format_tag(string $name, string $prefix = "#", bool $upper = false): string {
    return $prefix . $name;
}

function nickname(?string $custom): string {
    if ($custom !== null) {
        return $custom;
    }
    return "unknown";
}

echo format_tag("holyphp") . "\\n";
echo format_tag("holyphp", "@", true) . "\\n";
echo nickname(null) . "\\n";
echo nickname("ada") . "\\n";`,
      solutionCode: `<?php
function format_tag(string $name, string $prefix = "#", bool $upper = false): string {
    $label = $upper ? strtoupper($name) : $name;
    return $prefix . $label;
}

function nickname(?string $custom): string {
    if ($custom !== null) {
        return $custom;
    }
    return "guest";
}

echo format_tag("holyphp") . "\\n";
echo format_tag("holyphp", "@", true) . "\\n";
echo nickname(null) . "\\n";
echo nickname("ada") . "\\n";`,
      expectedOutput: '@HOLYPHP\nguest',
      sampleOutput: '#holyphp\n@holyphp\nunknown\nada',
      hint: 'Use $upper ? strtoupper($name) : $name inside format_tag, and return "guest" at the end of nickname.',
    },
    quiz: {
      id: 'u03-q2',
      question: 'Why should you guard a ?string value with $custom !== null before using it as a string?',
      options: [
        'It narrows away null so the non-null path is guaranteed to hold a string',
        'It converts integers to strings automatically',
        'It makes the parameter optional at the call site',
      ],
      answer: 0,
      explanation: 'A nullable ?string can be null; checking !== null guarantees the branch holds a real string before you return or inspect it.',
    },
  },
  {
    unitSlug: '03-functions',
    unitNum: 3,
    unitTitle: 'Functions & Scope',
    unitSummary:
      'Write typed functions, default and nullable parameters, closures with explicit scope capture, and recursive or higher-order helpers.',
    slug: '03-closures-and-use',
    lessonNum: 3,
    title: 'Closures & Scope',
    summary:
      'Functions do not leak outer local variables automatically. Capture them explicitly with use ($x), use (&$x), or short arrow syntax.',
    duration: '9 min',
    explanation: [
      {
        heading: 'Explicit scope capture with use',
        paragraphs: [
          'Every function in HolyPHP has its own local scope. An anonymous function (closure) only sees surrounding variables that you list in its use (...) clause.',
          'By default, use ($tax) copies the value at the moment the closure is created. Even if a mutable outer variable changes later, the closure keeps the snapshot it captured.',
        ],
        bullets: [
          'use ($tax) captures a value snapshot when the closure is defined.',
          'use (&$total) captures a mutable binding so assignments inside the closure update the outer variable.',
          'Listing captures explicitly makes data dependencies visible right in the closure header.',
        ],
        codeNote:
          'Variables declared with let are immutable by default. To reassign an outer variable after creating a closure, declare it with let mut.',
      },
      {
        heading: 'Concise arrow functions',
        paragraphs: [
          'For single-expression callbacks, arrow syntax fn(int $n): int => $n * $factor removes boilerplate. Arrow functions automatically capture outer variables by value.',
          'Use arrow functions for short pure transforms and full function (...) use (...) closures when you need multiple statements or by-reference mutation.',
        ],
        bullets: [
          'Arrow syntax: fn(int $n): int => $n * $factor.',
          'Outer variables read in an arrow body are captured by value automatically.',
          'Switch to function (...) use (&$acc) when the callback must mutate an outer accumulator.',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
$factor = 3;
$triple = fn(int $n): int => $n * $factor;

$total = 0;
$add = function (int $n) use (&$total): void {
    $total = $total + $n;
};
$add(10);
echo $triple(4) . " " . $total . "\\n";`,
      python: `factor = 3
triple = lambda n: n * factor

total = 0
def add(n: int) -> None:
    nonlocal total
    total += n`,
      php: `<?php
$factor = 3;
$triple = fn(int $n): int => $n * $factor;

$total = 0;
$add = function (int $n) use (&$total): void {
    $total += $n;
};`,
      note: 'HolyPHP follows PHP’s explicit capture model: regular closures require use ($x) for value capture or use (&$x) to mutate an outer variable, while arrow functions capture by value.',
    },
    exercise: {
      id: 'u03-l03',
      filename: 'counter_closure.hphp',
      goal: 'Change the closure capture from by-value to by-reference so calling $add(10) and $add(25) updates the outer $total to 35.',
      starterCode: `<?php
$total = 0;
$add = function (int $n) use ($total): void {
    $total = $total + $n;
};

$add(10);
$add(25);
echo "total: " . $total . "\\n";`,
      solutionCode: `<?php
$total = 0;
$add = function (int $n) use (&$total): void {
    $total = $total + $n;
};

$add(10);
$add(25);
echo "total: " . $total . "\\n";`,
      expectedOutput: 'total: 35',
      sampleOutput: 'total: 0',
      hint: 'Add & before $total inside the use (...) clause: use (&$total).',
    },
    quiz: {
      id: 'u03-q3',
      question: 'What happens if a closure uses use ($tax) instead of use (&$tax) and $tax is later reassigned?',
      options: [
        'The closure keeps the value $tax held when the closure was created',
        'The closure fails to compile with a lifetime error',
        'The closure always reads the newest value of $tax',
      ],
      answer: 0,
      explanation: 'use ($tax) takes a snapshot by value at creation time; later reassignments to $tax do not affect the closure.',
    },
  },
  {
    unitSlug: '03-functions',
    unitNum: 3,
    unitTitle: 'Functions & Scope',
    unitSummary:
      'Write typed functions, default and nullable parameters, closures with explicit scope capture, and recursive or higher-order helpers.',
    slug: '04-recursion-and-composition',
    lessonNum: 4,
    title: 'Recursion & Composition',
    summary:
      'Solve self-similar problems with base-case recursion and build reusable helpers by accepting or returning callable functions.',
    duration: '10 min',
    explanation: [
      {
        heading: 'Base case plus smaller step',
        paragraphs: [
          'A recursive function calls itself on a strictly smaller input until it hits a base case that returns directly without recursing.',
          'Every recursive call gets its own stack frame with its own parameter values. Without a reachable base case, the stack overflows.',
        ],
        bullets: [
          'Write the base case first (for example, if ($n <= 1) { return 1; }).',
          'Move strictly closer to the base case on every recursive call ($n - 1).',
          'Use loops for huge linear counts; use recursion when the problem naturally splits into subproblems.',
        ],
      },
      {
        heading: 'Higher-order functions with callable',
        paragraphs: [
          'Functions can be passed as arguments or returned as values using the callable type. This lets you separate control flow (run twice, retry, transform) from the specific operation.',
          'Factory functions pair naturally with closures: make_adder(int $base): callable captures $base and hands back a specialized function.',
        ],
        bullets: [
          'Accept callbacks with callable $fn and invoke them directly: $fn($x).',
          'Return closures with : callable to specialize behavior with captured configuration.',
          'Pass arrow functions inline for readable call sites: apply_twice(3, fn(int $n): int => $n + 4).',
        ],
        codeNote:
          'When composing two calls like $fn($fn($x)), the output of the first call flows straight into the second without extra temporary variables.',
      },
    ],
    comparisons: {
      holyphp: `<?php
function make_adder(int $base): callable {
    return function (int $x) use ($base): int {
        return $base + $x;
    };
}

$add5 = make_adder(5);
echo $add5(12) . "\\n";`,
      python: `def make_adder(base: int):
    def add(x: int) -> int:
        return base + x
    return add

add5 = make_adder(5)
print(add5(12))`,
      note: 'HolyPHP types both callback parameters and returned closures as callable. Explicit use ($base) makes captured state clear inside factory functions.',
    },
    exercise: {
      id: 'u03-l04',
      filename: 'compose.hphp',
      goal: 'Fix factorial so it multiplies $n by factorial($n - 1), and update apply_twice so it applies $fn twice instead of once.',
      starterCode: `<?php
function factorial(int $n): int {
    if ($n <= 1) {
        return 1;
    }
    return $n;
}

function apply_twice(int $x, callable $fn): int {
    return $fn($x);
}

$step = fn(int $n): int => $n + 4;
echo "fact: " . factorial(5) . "\\n";
echo "twice: " . apply_twice(3, $step) . "\\n";`,
      solutionCode: `<?php
function factorial(int $n): int {
    if ($n <= 1) {
        return 1;
    }
    return $n * factorial($n - 1);
}

function apply_twice(int $x, callable $fn): int {
    return $fn($fn($x));
}

$step = fn(int $n): int => $n + 4;
echo "fact: " . factorial(5) . "\\n";
echo "twice: " . apply_twice(3, $step) . "\\n";`,
      expectedOutput: 'fact: 120\ntwice: 11',
      sampleOutput: 'fact: 5\ntwice: 7',
      hint: 'Return $n * factorial($n - 1) in factorial, and $fn($fn($x)) in apply_twice.',
    },
    quiz: {
      id: 'u03-q4',
      question: 'What two parts must every terminating recursive function have?',
      options: [
        'A base case that stops recursion and a step that moves closer to it',
        'A global counter and a try/catch block',
        'A default parameter and an arrow function',
      ],
      answer: 0,
      explanation: 'A reachable base case stops the call chain, and every recursive call must shrink the problem toward that base case.',
    },
  },
];
