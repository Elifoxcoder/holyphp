import type { Lesson } from './types';

const UNIT_SUMMARY =
  'Write, check, and run native HolyPHP programs from scratch — variables, string interpolation, expressions, and the CLI workflow.';

export const unit01: Lesson[] = [
  {
    unitSlug: '01-fundamentals',
    unitNum: 1,
    unitTitle: 'Language Fundamentals',
    unitSummary: UNIT_SUMMARY,
    slug: '01-hello-native',
    lessonNum: 1,
    title: 'Hello, Native',
    summary:
      'Run your first HolyPHP file and see how source code compiles straight to a native binary.',
    duration: '4 min',
    visualizer: 'compilation-pipeline',
    explanation: [
      {
        heading: 'PHP syntax, native execution',
        paragraphs: [
          'HolyPHP files use the `.hphp` extension and start with `<?php`. There is no bytecode interpreter or virtual machine sitting between your code and the CPU: `hphp` parses, type-checks, compiles to native machine code, and links an executable.',
          'Because type errors are caught before the binary ever runs, you get fast feedback while keeping familiar `$variable` syntax and curly-brace blocks.',
        ],
        bullets: [
          '`.hphp` files begin with `<?php` just like PHP scripts.',
          'No closing `?>` tag is needed in standalone files.',
          'Top-level statements run directly from top to bottom without requiring a `main()` function.',
        ],
      },
      {
        heading: 'Three commands to remember',
        paragraphs: [
          'Most day-to-day work uses three subcommands on the `hphp` CLI:',
        ],
        bullets: [
          '`hphp check file.hphp` — parses and type-checks without running code or writing a binary.',
          '`hphp run file.hphp` — compiles to a native executable and runs it right away.',
          '`hphp build file.hphp` — writes a standalone native binary you can execute directly.',
        ],
      },
      {
        heading: 'Writing to stdout with println and echo',
        paragraphs: [
          '`println()` writes a value followed by a newline, which makes it the cleanest default for terminal output. `echo` writes raw output with no trailing newline, so you add `"\\n"` yourself when you want one.',
        ],
        codeNote: 'println("Ready");  // adds newline automatically\necho "Ready\\n";    // explicit newline',
      },
    ],
    comparisons: {
      holyphp: `<?php
println("Hello, HolyPHP!");
echo "No trailing newline here";`,
      python: `print("Hello, Python!")
print("No trailing newline here", end="")`,
      php: `<?php
echo "Hello, PHP!\\n";
echo "No trailing newline here";`,
      note: 'HolyPHP borrows PHP\'s `<?php` opener and `echo`, adds `println()` for line-oriented output, and compiles ahead of time instead of interpreting.',
    },
    exercise: {
      id: 'u01-l01',
      filename: 'hello.hphp',
      goal: 'Change the greeting to `Hello, HolyPHP!` and add a second `println` line that outputs `Compiled to native code.`',
      starterCode: `<?php
println("Hello, world!");`,
      solutionCode: `<?php
println("Hello, HolyPHP!");
println("Compiled to native code.");`,
      expectedOutput: 'Hello, HolyPHP!\nCompiled to native code.',
      sampleOutput: 'Hello, world!',
      hint: 'Use two `println("...");` calls, matching the capitalization and punctuation exactly.',
    },
    quiz: {
      id: 'u01-q1',
      question: 'What happens when you run `hphp run app.hphp`?',
      options: [
        'It compiles `app.hphp` to native code and executes the resulting binary.',
        'It starts a long-running PHP interpreter daemon in the background.',
        'It transpiles `app.hphp` to JavaScript and invokes Node.',
      ],
      answer: 0,
      explanation:
        'HolyPHP is an ahead-of-time native compiler: `hphp run` compiles, links, and executes your program directly.',
    },
  },
  {
    unitSlug: '01-fundamentals',
    unitNum: 1,
    unitTitle: 'Language Fundamentals',
    unitSummary: UNIT_SUMMARY,
    slug: '02-variables-and-interpolation',
    lessonNum: 2,
    title: 'Variables & Interpolation',
    summary:
      'Store values in variables, understand how inference locks their type, and build readable strings with interpolation.',
    duration: '5 min',
    explanation: [
      {
        heading: 'Variables keep a consistent type',
        paragraphs: [
          'Assign a value to a `$name` variable to declare it. You do not have to write a type on every line — HolyPHP infers the type from the first assignment and rejects incompatible reassignments at compile time.',
          'When you want a shared named constant, declare it inside a class with `public const` and read it with `Config::NAME`.',
        ],
        bullets: [
          'Variable names start with `$` and are case-sensitive (`$user` and `$User` are distinct).',
          'Reassigning a value of the same type (`$count = 1; $count = 2;`) works as expected.',
          'Reassigning a different type (`$count = "two";`) is a compile-time error.',
        ],
      },
      {
        heading: 'Double quotes vs single quotes',
        paragraphs: [
          'Double-quoted strings interpolate variables directly: `"Hi, $name"` embeds the value of `$name`. Wrap the variable in braces (`"{$name}"`) whenever text touches it with no space.',
          'Single-quoted strings are literal. Use them when you want characters like `$price` printed verbatim without substitution.',
        ],
        bullets: [
          '`"Runtime: $lang $version"` interpolates both variables.',
          '`\'Literal: $lang\'` outputs the characters `$lang` unchanged.',
          'The dot operator (`.`) joins two strings explicitly: `"a" . "b"`.',
        ],
        codeNote: '$name = "Ada";\nprintln("Hello, {$name}!"); // Hello, Ada!\nprintln(\'Hello, $name!\');   // Hello, $name!',
      },
      {
        heading: 'Watch how booleans print',
        paragraphs: [
          'Just like PHP, interpolating a `bool` inside double quotes turns `true` into `"1"` and `false` into an empty string. When you want the words `"true"` or `"false"`, cast explicitly with `(string)$flag`.',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
$lang = "HolyPHP";
$version = "2.4.0";
println("Runtime: $lang $version");
println('Raw: $lang');`,
      python: `lang = "Python"
version = "3.13"
print(f"Runtime: {lang} {version}")
print("Raw: {lang}")`,
      php: `<?php
$lang = "PHP";
$version = "8.4";
echo "Runtime: $lang $version\\n";
echo 'Raw: $lang' . "\\n";`,
      note: 'Double-quoted interpolation matches PHP verbatim, while single quotes keep `$` literal. Unlike Python, no `f` prefix is needed.',
    },
    exercise: {
      id: 'u01-l02',
      filename: 'profile.hphp',
      goal: 'Update `$lang` to `"HolyPHP"`, `$version` to `"2.4.0"`, and switch `println` to double quotes so it outputs `Runtime: HolyPHP 2.4.0`.',
      starterCode: `<?php
$lang = "PHP";
$version = "1.0";
println('Runtime: $lang $version');`,
      solutionCode: `<?php
$lang = "HolyPHP";
$version = "2.4.0";
println("Runtime: $lang $version");`,
      expectedOutput: 'Runtime: HolyPHP 2.4.0',
      sampleOutput: 'Runtime: $lang $version',
      hint: 'Single quotes prevent interpolation. Change the quotes around `"Runtime: $lang $version"` to double quotes.',
    },
    quiz: {
      id: 'u01-q2',
      question: 'Given `$name = "Ada";`, what does `println(\'Hi, $name\');` output?',
      options: ['Hi, Ada', 'Hi, $name', 'A compile-time error'],
      answer: 1,
      explanation:
        'Single-quoted strings do not interpolate variables in HolyPHP, so `$name` is printed literally.',
    },
  },
  {
    unitSlug: '01-fundamentals',
    unitNum: 1,
    unitTitle: 'Language Fundamentals',
    unitSummary: UNIT_SUMMARY,
    slug: '03-expressions-and-output',
    lessonNum: 3,
    title: 'Expressions & Output',
    summary:
      'Compute numbers reliably, avoid float exponentiation surprises with `pow()`, and format lines with `printf` and `sprintf`.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Arithmetic and division',
        paragraphs: [
          'HolyPHP supports `+`, `-`, `*`, `/`, `%`, compound assignments (`+=`, `-=`, `*=`), and increment/decrement (`++`, `--`). Use parentheses whenever combining operations so precedence is unmistakable.',
          'Regular division (`/`) returns a floating-point result even on integers (`7 / 4` produces `1.75`). When you want whole-number quotient division, call `intdiv(7, 4)`, which returns `1`.',
        ],
        bullets: [
          '`7 / 4` evaluates to `1.75`.',
          '`intdiv(7, 4)` evaluates to `1`.',
          '`7 % 4` evaluates to `3` (remainder).',
        ],
      },
      {
        heading: 'Prefer `pow()` for exponentiation',
        paragraphs: [
          'Integer exponentiation works with `**` (for example, `2 ** 3` is `8`). In HolyPHP 2.4.0, always call `pow($base, $exp)` whenever the base or exponent is a `float` so the math stays accurate.',
        ],
        codeNote: '$squares = 2 ** 3;       // 8 (int base and int exponent)\n$growth = pow(1.05, 2);  // 1.1025 (safe for floats)',
      },
      {
        heading: 'Formatting strings with sprintf and printf',
        paragraphs: [
          '`printf()` formats placeholders and writes directly to stdout. `sprintf()` accepts the same placeholders and returns the formatted `string` so you can store or pass it along.',
        ],
        bullets: [
          '`%s` formats a string, `%d` an integer, and `%.2f` a float with two decimal places.',
          'Write `%%` when you want a literal percent sign in the output.',
          'Include `\\n` at the end of `printf()` format strings when you want a newline.',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
$subtotal = 50.0;
$total = $subtotal * pow(1.08, 1);
$line = sprintf("Total: $%.2f", $total);
println($line);`,
      python: `subtotal = 50.0
total = subtotal * (1.08 ** 1)
line = f"Total: \${total:.2f}"
print(line)`,
      php: `<?php
$subtotal = 50.0;
$total = $subtotal * pow(1.08, 1);
$line = sprintf("Total: $%.2f", $total);
echo $line . "\\n";`,
      note: '`sprintf()` and `printf()` follow C/PHP format specifiers (`%s`, `%d`, `%.2f`). Use `pow()` for float powers in HolyPHP 2.4.0.',
    },
    exercise: {
      id: 'u01-l03',
      filename: 'receipt.hphp',
      goal: 'Compute `$tax` (`$subtotal * $rate`), add it to `$subtotal` for `$total`, and compute `$points` using `pow(2.0, 3)` so it outputs `Total: $54.00` and `Points: 8`.',
      starterCode: `<?php
$subtotal = 50.0;
$rate = 0.08;
$tax = 0.0;
$total = $subtotal + $tax;
$points = 0;
printf("Total: $%.2f\\n", $total);
println("Points: $points");`,
      solutionCode: `<?php
$subtotal = 50.0;
$rate = 0.08;
$tax = $subtotal * $rate;
$total = $subtotal + $tax;
$points = pow(2.0, 3);
printf("Total: $%.2f\\n", $total);
println("Points: $points");`,
      expectedOutput: 'Total: $54.00\nPoints: 8',
      sampleOutput: 'Total: $50.00\nPoints: 0',
      hint: 'Set `$tax = $subtotal * $rate;` and `$points = pow(2.0, 3);`.',
    },
    quiz: {
      id: 'u01-q3',
      question: 'Which function builds a formatted string and returns it without writing to stdout?',
      options: ['printf()', 'sprintf()', 'println()'],
      answer: 1,
      explanation:
        '`sprintf()` returns the formatted string; `printf()` writes directly to stdout and `println()` prints a value with a newline.',
    },
  },
  {
    unitSlug: '01-fundamentals',
    unitNum: 1,
    unitTitle: 'Language Fundamentals',
    unitSummary: UNIT_SUMMARY,
    slug: '04-unit-check-cli',
    lessonNum: 4,
    title: 'Unit Check: CLI Banner',
    summary:
      'Put variables, interpolation, arithmetic, and `sprintf` together into a compact build-status report.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Fast feedback before you build',
        paragraphs: [
          'Before running a script or compiling a release binary, `hphp check` validates syntax and types in milliseconds. Once it prints `no problems`, you can run with `hphp run` or produce a standalone executable with `hphp build`.',
        ],
        bullets: [
          '`hphp check status.hphp` verifies types without producing an artifact.',
          '`hphp run status.hphp` compiles and runs in one step.',
          '`hphp build status.hphp` creates a reusable native binary.',
        ],
      },
      {
        heading: 'Keep small CLI scripts readable',
        paragraphs: [
          'Even in a ten-line program, separating calculation from display makes bugs easy to spot: compute raw values first, format numbers into strings, then print each line in order.',
        ],
        codeNote: '$passed = $total - $failed;\n$rate = ($passed / $total) * 100.0;\n$summary = sprintf("Passed: %d/%d (%.1f%%)", $passed, $total, $rate);',
      },
    ],
    comparisons: {
      holyphp: `<?php
$service = "api";
$passed = 18;
$total = 20;
$pct = ($passed / $total) * 100.0;
println("Service: $service");
println(sprintf("Passed: %d/%d (%.1f%%)", $passed, $total, $pct));`,
      python: `service = "api"
passed = 18
total = 20
pct = (passed / total) * 100.0
print(f"Service: {service}")
print(f"Passed: {passed}/{total} ({pct:.1f}%)")`,
      php: `<?php
$service = "api";
$passed = 18;
$total = 20;
$pct = ($passed / $total) * 100.0;
echo "Service: $service\\n";
echo sprintf("Passed: %d/%d (%.1f%%)\\n", $passed, $total, $pct);`,
      note: 'All three scripts look nearly identical; the difference is that HolyPHP compiles the banner to a standalone binary with `hphp build`.',
    },
    exercise: {
      id: 'u01-l04',
      filename: 'status.hphp',
      goal: 'Compute `$passed` as `$total - $failed` and `$pct` as `($passed / $total) * 100.0`, then print the banner ending with `Passed: 18/20 (90.0%)`.',
      starterCode: `<?php
$service = "billing-api";
$total = 20;
$failed = 2;
$passed = 0;
$pct = 0.0;
println("Service: $service");
println(sprintf("Passed: %d/%d (%.1f%%)", $passed, $total, $pct));`,
      solutionCode: `<?php
$service = "billing-api";
$total = 20;
$failed = 2;
$passed = $total - $failed;
$pct = ($passed / $total) * 100.0;
println("Service: $service");
println(sprintf("Passed: %d/%d (%.1f%%)", $passed, $total, $pct));`,
      expectedOutput: 'Service: billing-api\nPassed: 18/20 (90.0%)',
      sampleOutput: 'Service: billing-api\nPassed: 0/20 (0.0%)',
      hint: 'Assign `$passed = $total - $failed;` and `$pct = ($passed / $total) * 100.0;`.',
    },
    quiz: {
      id: 'u01-q4',
      question: 'Which command checks types and syntax without running the program or emitting a binary?',
      options: ['hphp run', 'hphp check', 'hphp build'],
      answer: 1,
      explanation:
        '`hphp check` runs the front-end parser and type checker only, making it the fastest way to verify a file.',
    },
  },
];
