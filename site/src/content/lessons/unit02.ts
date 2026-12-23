import type { Lesson } from './types';

const UNIT_SUMMARY =
  'Write predictable logic with static types, explicit casts, strict boolean conditions, match expressions, and loops.';

export const unit02: Lesson[] = [
  {
    unitSlug: '02-types-control',
    unitNum: 2,
    unitTitle: 'Types & Control Flow',
    unitSummary: UNIT_SUMMARY,
    slug: '01-static-types',
    lessonNum: 1,
    title: 'Static Types & Casting',
    summary:
      'Annotate scalar values with colon types, rely on inference elsewhere, and convert between types explicitly.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Four core scalar types',
        paragraphs: [
          'HolyPHP tracks `int`, `float`, `string`, and `bool` statically. You can rely on inference (`$count = 3;`) or write an explicit annotation with a colon after the variable name (`$count: int = 3;`).',
          'Explicit annotations shine when initializing an accumulator or documenting the exact contract a block expects.',
        ],
        bullets: [
          '`$count: int = 3;` — whole numbers.',
          '`$price: float = 9.5;` — floating-point numbers.',
          '`$label: string = "item";` — text.',
          '`$ready: bool = true;` — boolean flags.',
        ],
      },
      {
        heading: 'Type mismatches fail at compile time',
        paragraphs: [
          'Once a variable is bound to `int`, assigning `"three"` to it does not silently coerce — the compiler rejects the file with `cannot assign string to int`.',
          'That strictness prevents subtle bugs where text from a config value or user input accidentally enters arithmetic.',
        ],
        codeNote: '$count: int = "three";\n// error: cannot initialize $count (type int) with string',
      },
      {
        heading: 'Explicit casts and quick inspection',
        paragraphs: [
          'Convert between scalar types intentionally using `(int)`, `(float)`, `(string)`, and `(bool)`. When you want to inspect a value while experimenting, `gettype($v)` returns its type name and `var_dump($v)` prints both type and value.',
        ],
        bullets: [
          '`(int)"42"` parses the string into `42`.',
          '`(int)3.75` truncates the decimal part to `3`.',
          '`(string)true` returns `"true"` (unlike double-quote interpolation, which prints `"1"`).',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
$raw: string = "42";
$count: int = (int)$raw;
$ratio: float = (float)$count / 8;
println("count=$count ratio=$ratio");`,
      python: `raw: str = "42"
count: int = int(raw)
ratio: float = float(count) / 8
print(f"count={count} ratio={ratio}")`,
      php: `<?php
$raw = "42";
$count = (int)$raw;
$ratio = (float)$count / 8;
echo "count=$count ratio=$ratio\\n";`,
      note: 'HolyPHP puts variable annotations after a colon (`$raw: string`). Unlike Python hints or PHP dynamic variables, the compiler enforces them.',
    },
    exercise: {
      id: 'u02-l01',
      filename: 'convert.hphp',
      goal: 'Fix the compile-time type error by casting `$raw` to `int` so the program prints `Pages: 3, Parsed: 42`.',
      starterCode: `<?php
$raw: string = "42";
$parsed: int = $raw;
$items: int = 14;
$perPage: int = 4;
$pages: int = intdiv($items, $perPage);
println("Pages: $pages, Parsed: $parsed");`,
      solutionCode: `<?php
$raw: string = "42";
$parsed: int = (int)$raw;
$items: int = 14;
$perPage: int = 4;
$pages: int = intdiv($items, $perPage);
println("Pages: $pages, Parsed: $parsed");`,
      expectedOutput: 'Pages: 3, Parsed: 42',
      sampleOutput: '',
      hint: 'Wrap `$raw` in an explicit cast: `$parsed: int = (int)$raw;`.',
    },
    quiz: {
      id: 'u02-q1',
      question: 'What happens if you write `$count: int = 3; $count = "hello";` in HolyPHP?',
      options: [
        'It compiles and switches `$count` to `string` at runtime.',
        'It fails to compile with a type mismatch error (`cannot assign string to int`).',
        'It converts `"hello"` to `0` automatically.',
      ],
      answer: 1,
      explanation:
        'Variables keep a fixed static type in HolyPHP, so assigning a `string` to an `int` fails during compilation.',
    },
  },
  {
    unitSlug: '02-types-control',
    unitNum: 2,
    unitTitle: 'Types & Control Flow',
    unitSummary: UNIT_SUMMARY,
    slug: '02-branches-and-match',
    lessonNum: 2,
    title: 'Branches & match',
    summary:
      'Write explicit boolean checks in `if`/`else` and map values cleanly with `match` expressions.',
    duration: '6 min',
    explanation: [
      {
        heading: '`if` requires a real `bool`',
        paragraphs: [
          'HolyPHP refuses truthy/falsy shortcuts inside `if (...)`. Passing an `int` like `if ($count)` fails at compile time with `if condition must be bool, got int`.',
          'Write the exact question you mean: `$count > 0`, `$name !== ""`, or `$ready === true`.',
        ],
        bullets: [
          'Use `===` and `!==` for strict equality and inequality.',
          'Combine conditions with `&&` (and), `||` (or), and `!` (not).',
          'Chain mutually exclusive branches with `else if` and a final `else`.',
        ],
      },
      {
        heading: 'Use `match` when mapping values',
        paragraphs: [
          '`match ($value)` is an expression that returns a result directly. Each arm maps one or more patterns separated by commas to a value with `=>`, with no fall-through bugs between arms.',
          'Always include a `default => ...` arm so unexpected values produce a clear fallback.',
        ],
        codeNote: '$label = match ($code) {\n    200, 201 => "OK",\n    404 => "Not Found",\n    default => "Unknown",\n};',
      },
    ],
    comparisons: {
      holyphp: `<?php
$code = 404;
$label = match ($code) {
    200, 201 => "OK",
    404 => "Not Found",
    default => "Unknown",
};
if ($code >= 400) {
    println("Error $code: $label");
}`,
      python: `code = 404
match code:
    case 200 | 201:
        label = "OK"
    case 404:
        label = "Not Found"
    case _:
        label = "Unknown"
if code >= 400:
    print(f"Error {code}: {label}")`,
      php: `<?php
$code = 404;
$label = match ($code) {
    200, 201 => "OK",
    404 => "Not Found",
    default => "Unknown",
};
if ($code >= 400) {
    echo "Error $code: $label\\n";
}`,
      note: 'HolyPHP\'s `match` expression mirrors PHP 8\'s syntax, and its strict `bool` rule catches accidental `if ($code)` checks at compile time.',
    },
    exercise: {
      id: 'u02-l02',
      filename: 'http_status.hphp',
      goal: 'Add the `404 => "Not Found"` and `500 => "Server Error"` arms to `match ($code)` so the program prints `Error 404: Not Found`.',
      starterCode: `<?php
$code = 404;
$label = match ($code) {
    200, 201 => "OK",
    default => "Unknown",
};
if ($code >= 400) {
    println("Error $code: $label");
} else {
    println("Status $code: $label");
}`,
      solutionCode: `<?php
$code = 404;
$label = match ($code) {
    200, 201 => "OK",
    404 => "Not Found",
    500 => "Server Error",
    default => "Unknown",
};
if ($code >= 400) {
    println("Error $code: $label");
} else {
    println("Status $code: $label");
}`,
      expectedOutput: 'Error 404: Not Found',
      sampleOutput: 'Error 404: Unknown',
      hint: 'Add two arms above `default`: `404 => "Not Found",` and `500 => "Server Error",`.',
    },
    quiz: {
      id: 'u02-q2',
      question: 'Why does `if ($items)` fail to compile when `$items` is an `int`?',
      options: [
        'HolyPHP does not allow integers to be used in comparisons.',
        '`if` conditions must be strictly `bool`, with no implicit int-to-bool coercion.',
        'Variable names inside `if` must be wrapped in braces.',
      ],
      answer: 1,
      explanation:
        'HolyPHP requires an explicit `bool` expression such as `if ($items > 0)` instead of relying on truthiness.',
    },
  },
  {
    unitSlug: '02-types-control',
    unitNum: 2,
    unitTitle: 'Types & Control Flow',
    unitSummary: UNIT_SUMMARY,
    slug: '03-loops',
    lessonNum: 3,
    title: 'Loops & Control',
    summary:
      'Walk lists and maps with `foreach`, run counted ranges with `for`, loop conditionally with `while`, and control flow with `continue` and `break`.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Pick the loop that matches your data',
        paragraphs: [
          'Choosing the clearest loop form removes index boilerplate and off-by-one bugs.',
        ],
        bullets: [
          '`foreach ($items as $item)` — iterate lists without managing an index (or `$map as $key => $val` for maps).',
          '`for ($i = 0; $i < $n; $i++)` — step through a numeric range when the index itself matters.',
          '`while ($cond)` — repeat as long as a `bool` condition remains true.',
        ],
      },
      {
        heading: 'Steer iterations with `continue` and `break`',
        paragraphs: [
          '`continue` skips the rest of the current iteration and moves to the next item — handy for filtering out invalid or irrelevant entries without deep nesting.',
          '`break` exits the enclosing loop immediately once you have found what you need.',
        ],
        codeNote: 'foreach ($nums as $n) {\n    if ($n <= 0) {\n        continue;\n    }\n    $sum += $n;\n}',
      },
      {
        heading: 'Initialize accumulators outside the loop',
        paragraphs: [
          'Declare counters and totals (`$count = 0;`, `$sum = 0;`) before the loop starts so their type is fixed and their value persists after the loop finishes.',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
$nums = [10, -5, 20, 0, 15, -2];
$sum = 0;
foreach ($nums as $n) {
    if ($n <= 0) {
        continue;
    }
    $sum += $n;
}
println("Sum: $sum");`,
      python: `nums = [10, -5, 20, 0, 15, -2]
total = 0
for n in nums:
    if n <= 0:
        continue
    total += n
print(f"Sum: {total}")`,
      php: `<?php
$nums = [10, -5, 20, 0, 15, -2];
$sum = 0;
foreach ($nums as $n) {
    if ($n <= 0) {
        continue;
    }
    $sum += $n;
}
echo "Sum: $sum\\n";`,
      note: 'HolyPHP loops match PHP directly (`foreach`, `for`, `while`), including `continue` and `break` semantics.',
    },
    exercise: {
      id: 'u02-l03',
      filename: 'filter_sum.hphp',
      goal: 'Skip zero and negative values using `continue` so the loop counts and sums only positive numbers: `Count: 3, Sum: 45`.',
      starterCode: `<?php
$nums = [10, -5, 20, 0, 15, -2];
$count = 0;
$sum = 0;
foreach ($nums as $n) {
    $count += 1;
    $sum += $n;
}
println("Count: $count, Sum: $sum");`,
      solutionCode: `<?php
$nums = [10, -5, 20, 0, 15, -2];
$count = 0;
$sum = 0;
foreach ($nums as $n) {
    if ($n <= 0) {
        continue;
    }
    $count += 1;
    $sum += $n;
}
println("Count: $count, Sum: $sum");`,
      expectedOutput: 'Count: 3, Sum: 45',
      sampleOutput: 'Count: 6, Sum: 38',
      hint: 'Add `if ($n <= 0) { continue; }` at the top of the `foreach` body.',
    },
    quiz: {
      id: 'u02-q3',
      question: 'What does `continue` do inside a `foreach` loop?',
      options: [
        'Exits the entire loop immediately.',
        'Skips the rest of the current iteration and moves to the next element.',
        'Restarts the loop from the first element.',
      ],
      answer: 1,
      explanation:
        '`continue` jumps straight to the next iteration, while `break` terminates the loop completely.',
    },
  },
  {
    unitSlug: '02-types-control',
    unitNum: 2,
    unitTitle: 'Types & Control Flow',
    unitSummary: UNIT_SUMMARY,
    slug: '04-control-flow-challenge',
    lessonNum: 4,
    title: 'Challenge: FizzBuzz Report',
    summary:
      'Combine a counted loop, ordered strict conditionals, and typed counters into a verified FizzBuzz summary.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Order conditions from most specific to general',
        paragraphs: [
          'In an `if / else if` chain, the first branch that evaluates to `true` wins and the rest are skipped. Any number divisible by `15` is also divisible by `3`, so checking `% 3` first swallows `FizzBuzz` before it can ever run.',
        ],
        bullets: [
          'Check `$i % 15 === 0` first.',
          'Check `$i % 3 === 0` second.',
          'Check `$i % 5 === 0` third.',
          'Use `else` for plain numbers.',
        ],
      },
      {
        heading: 'Track totals to verify behavior',
        paragraphs: [
          'Keeping integer counters alongside the output lets you confirm at a glance that every branch ran the expected number of times across `1..15`.',
        ],
        codeNote: '$fizz: int = 0;\n$buzz: int = 0;\n$fizzbuzz: int = 0;',
      },
    ],
    comparisons: {
      holyphp: `<?php
for ($i = 1; $i <= 15; $i++) {
    if ($i % 15 === 0) {
        println("FizzBuzz");
    } else if ($i % 3 === 0) {
        println("Fizz");
    } else if ($i % 5 === 0) {
        println("Buzz");
    } else {
        println((string)$i);
    }
}`,
      python: `for i in range(1, 16):
    if i % 15 == 0:
        print("FizzBuzz")
    elif i % 3 == 0:
        print("Fizz")
    elif i % 5 == 0:
        print("Buzz")
    else:
        print(i)`,
      php: `<?php
for ($i = 1; $i <= 15; $i++) {
    if ($i % 15 === 0) {
        echo "FizzBuzz\\n";
    } elseif ($i % 3 === 0) {
        echo "Fizz\\n";
    } elseif ($i % 5 === 0) {
        echo "Buzz\\n";
    } else {
        echo "$i\\n";
    }
}`,
      note: 'HolyPHP\'s `for` loop and strict `===` make FizzBuzz identical in shape to PHP, with `(string)$i` keeping the `println` argument explicitly typed.',
    },
    exercise: {
      id: 'u02-l04',
      filename: 'fizzbuzz.hphp',
      goal: 'Fix the branch order so multiples of 15 print `FizzBuzz` and increment `$fizzbuzz`, producing the summary `Fizz: 4, Buzz: 2, FizzBuzz: 1`.',
      starterCode: `<?php
$fizz: int = 0;
$buzz: int = 0;
$fizzbuzz: int = 0;

for ($i = 1; $i <= 15; $i++) {
    if ($i % 3 === 0) {
        println("Fizz");
        $fizz += 1;
    } else if ($i % 5 === 0) {
        println("Buzz");
        $buzz += 1;
    } else if ($i % 15 === 0) {
        println("FizzBuzz");
        $fizzbuzz += 1;
    } else {
        println((string)$i);
    }
}

println("Fizz: $fizz, Buzz: $buzz, FizzBuzz: $fizzbuzz");`,
      solutionCode: `<?php
$fizz: int = 0;
$buzz: int = 0;
$fizzbuzz: int = 0;

for ($i = 1; $i <= 15; $i++) {
    if ($i % 15 === 0) {
        println("FizzBuzz");
        $fizzbuzz += 1;
    } else if ($i % 3 === 0) {
        println("Fizz");
        $fizz += 1;
    } else if ($i % 5 === 0) {
        println("Buzz");
        $buzz += 1;
    } else {
        println((string)$i);
    }
}

println("Fizz: $fizz, Buzz: $buzz, FizzBuzz: $fizzbuzz");`,
      expectedOutput: 'Fizz: 4, Buzz: 2, FizzBuzz: 1',
      sampleOutput: `1
2
Fizz
4
Buzz
Fizz
7
8
Fizz
Buzz
11
Fizz
13
14
Fizz
Fizz: 5, Buzz: 2, FizzBuzz: 0`,
      hint: 'Move the `if ($i % 15 === 0)` block to the top of the `if / else if` chain.',
    },
    quiz: {
      id: 'u02-q4',
      question: 'Why must `$i % 15 === 0` be checked before `$i % 3 === 0` in FizzBuzz?',
      options: [
        'The `%` operator only works with 15 on the first branch.',
        'Every multiple of 15 is also divisible by 3, so checking `% 3` first matches early and skips the `FizzBuzz` branch.',
        'HolyPHP evaluates `else if` branches in reverse order.',
      ],
      answer: 1,
      explanation:
        'An `if / else if` chain stops at the first `true` condition, so the combined case must come before either single-divisor check.',
    },
  },
];
