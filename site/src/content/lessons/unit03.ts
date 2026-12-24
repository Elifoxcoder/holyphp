import type { Lesson } from './types';

const UNIT_SUMMARY =
  'Package steps into reusable functions, handle optional values safely, keep variables private with scope, and build a Unit Converter Toolkit.';

export const unit03: Lesson[] = [
  {
    unitSlug: '03-functions',
    unitNum: 3,
    unitTitle: 'Functions & Organizing Code',
    unitSummary: UNIT_SUMMARY,
    slug: '01-typed-functions',
    lessonNum: 1,
    title: 'Building Reusable Tools (Functions)',
    summary:
      'Turn any useful chunk of code into a named tool you can call whenever you need it.',
    whyItMatters:
      'If you calculate a price with tax in ten places and the tax rate changes, you would have to fix all ten places by hand. Putting that logic inside one **function** means you write it once, test it once, and reuse it everywhere.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Think of a function like a coffee machine',
        paragraphs: [
          'You put **inputs** into a coffee machine (water and beans). Inside, it does a specific job you do not need to think about every morning. At the end, it hands you back a **result** (a cup of coffee).',
          'In HolyPHP, inputs are listed inside parentheses `(...)`, the return type comes after `:`, and the `return` keyword hands the finished result back to whoever called the function.',
        ],
        codeExample: {
          caption: 'A simple machine that doubles a whole number',
          code: `<?php

function doubleNumber(int $value): int {
    return $value * 2;
}

$firstResult = doubleNumber(7);
$secondResult = doubleNumber(15);

echo "First: $firstResult";
echo "Second: $secondResult";`,
          output: 'First: 14\nSecond: 30',
        },
        callout: {
          kind: 'why',
          title: 'Why write types on functions?',
          body: 'Writing `(int $value): int` acts like a clear label on a machine: "Feed me a whole number, and I promise to hand back a whole number." If someone accidentally passes `"hello"`, HolyPHP catches the mistake right away.',
        },
      },
      {
        heading: 'Functions that perform an action instead of returning a value',
        paragraphs: [
          'Not every function produces a value to save in a variable. If a function just prints a banner or greeting, write `: void` to mean "this function returns nothing."',
        ],
        codeExample: {
          caption: 'A void function prints a reusable heading',
          code: `<?php

function printBanner(string $title): void {
    echo "=== $title ===";
}

printBanner("Daily Summary");
printBanner("Weekly Summary");`,
          output: '=== Daily Summary ===\n=== Weekly Summary ===',
        },
      },
    ],
    exercise: {
      id: 'u03-l01',
      filename: 'area.hphp',
      goal: 'Write a function `rectangleArea(int $width, int $height): int` that returns `$width * $height`, then print `Room area: 24`.',
      starterCode: `<?php

function rectangleArea(int $width, int $height): int {
    return 0;
}

$area = rectangleArea(6, 4);
echo "Room area: $area";`,
      solutionCode: `<?php

function rectangleArea(int $width, int $height): int {
    return $width * $height;
}

$area = rectangleArea(6, 4);
echo "Room area: $area";`,
      expectedOutput: 'Room area: 24',
      sampleOutput: 'Room area: 0',
      hint: 'Replace `return 0;` with `return $width * $height;`.',
    },
    solutionWalkthrough: [
      '`function rectangleArea(int $width, int $height): int` declares a tool that expects two whole numbers and returns a whole number.',
      '`return $width * $height;` sends the calculated answer straight back to the caller.',
      '`$area = rectangleArea(6, 4);` saves `24` inside `$area`, which `echo` then displays.',
    ],
    quiz: {
      id: 'u03-q1',
      question: 'What does `: void` mean on a function?',
      options: [
        'The function performs work (like printing) and does not hand back a value.',
        'The function is broken and will never run.',
        'The function can only accept zero inputs.',
      ],
      answer: 0,
      explanation:
        '`: void` simply promises that the function does not return a value to store in a variable.',
    },
  },
  {
    unitSlug: '03-functions',
    unitNum: 3,
    unitTitle: 'Functions & Organizing Code',
    unitSummary: UNIT_SUMMARY,
    slug: '02-defaults-and-returns',
    lessonNum: 2,
    title: 'Default Inputs & Missing Values',
    summary:
      'Make functions convenient with sensible defaults and represent "nothing found" safely with null.',
    whyItMatters:
      'In real life, not every detail is always provided. Someone might skip an optional greeting, or a search might find zero matches. Default inputs and explicit missing values keep your program honest and crash-free.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Default parameter values',
        paragraphs: [
          'If an input usually has the same value, you can write a fallback directly inside the parentheses. Callers can skip it for the common case or pass a custom value when they need something different.',
        ],
        codeExample: {
          caption: 'A greeting with a sensible default',
          code: `<?php

function greet(string $name, string $greeting = "Hello"): string {
    return "$greeting, $name!";
}

echo greet("Sofia");
echo greet("Sofia", "Good evening");`,
          output: 'Hello, Sofia!\nGood evening, Sofia!',
        },
      },
      {
        heading: 'Returning early keeps code flat',
        paragraphs: [
          'When `return` runs, the function stops immediately and hands back the result. Checking special cases first and returning early saves you from deeply nested `if` / `else` blocks.',
        ],
        codeExample: {
          caption: 'Checking invalid input first with an early return',
          code: `<?php

function discountPercent(int $orderTotal): int {
    if ($orderTotal < 50) {
        return 0;
    }

    if ($orderTotal < 100) {
        return 10;
    }

    return 20;
}

echo "Discount: " . discountPercent(120) . "%";`,
          output: 'Discount: 20%',
        },
      },
      {
        heading: 'Saying "no value" safely with ?string and null',
        paragraphs: [
          'Suppose you search for a nickname and it does not exist. Returning `""` or `"NONE"` can confuse other code. Instead, HolyPHP uses `null` to mean "intentionally empty — no value here."',
          'Adding a question mark in front of a type — like `?string` — tells the computer: "This is either a real piece of text OR `null`." That forces callers to check before using it.',
        ],
        codeExample: {
          caption: 'Returning null when a lookup has no match',
          code: `<?php

function findCapital(string $country): ?string {
    if ($country == "Switzerland") {
        return "Bern";
    }

    return null;
}

$capital = findCapital("Mars");

if ($capital === null) {
    echo "No capital found.";
} else {
    echo "Capital: $capital";
}`,
          output: 'No capital found.',
        },
        callout: {
          kind: 'tip',
          title: 'Use === null to check for empty',
          body: 'Three equals signs (`===`) check both the value AND the exact type, so `0` or `""` are never accidentally confused with `null`.',
        },
      },
    ],
    exercise: {
      id: 'u03-l02',
      filename: 'lookup_label.hphp',
      goal: 'Complete `tierLabel(int $points): ?string` so `100` or more returns `"Gold"`, `50` to `99` returns `"Silver"`, and anything below `50` returns `null`.',
      starterCode: `<?php

function tierLabel(int $points): ?string {
    if ($points >= 100) {
        return "Gold";
    }

    return null;
}

$first = tierLabel(75);
$second = tierLabel(20);

echo "75 -> " . ($first === null ? "None" : $first);
echo "20 -> " . ($second === null ? "None" : $second);`,
      solutionCode: `<?php

function tierLabel(int $points): ?string {
    if ($points >= 100) {
        return "Gold";
    }

    if ($points >= 50) {
        return "Silver";
    }

    return null;
}

$first = tierLabel(75);
$second = tierLabel(20);

echo "75 -> " . ($first === null ? "None" : $first);
echo "20 -> " . ($second === null ? "None" : $second);`,
      expectedOutput: '75 -> Silver\n20 -> None',
      sampleOutput: '75 -> None\n20 -> None',
      hint: 'Add `if ($points >= 50) { return "Silver"; }` right before `return null;`.',
    },
    solutionWalkthrough: [
      'The return type `?string` clearly signals that callers might receive either text or `null`.',
      'Early returns handle `"Gold"` first, then `"Silver"`, and fall back to `null` below `50`.',
      'At the bottom, `=== null` safely turns `null` into the readable word `"None"` before printing.',
    ],
    quiz: {
      id: 'u03-q2',
      question: 'When should a function return `?string` instead of `string`?',
      options: [
        'When there is a real chance that no text result exists (so `null` is a valid answer).',
        'Whenever the text is longer than 10 letters.',
        'Always, because question marks make code faster.',
      ],
      answer: 0,
      explanation:
        'A nullable type (`?string`) communicates honestly that "no answer found" (`null`) is possible.',
    },
  },
  {
    unitSlug: '03-functions',
    unitNum: 3,
    unitTitle: 'Functions & Organizing Code',
    unitSummary: UNIT_SUMMARY,
    slug: '03-closures-and-use',
    lessonNum: 3,
    title: 'Scope & Small Inline Functions',
    summary:
      'Learn why variables inside a function stay private, and how to create small inline functions on the fly.',
    whyItMatters:
      'In a large program with hundreds of variables, if every function could secretly overwrite every other function\'s variables, bugs would explode. Private rooms (called **scope**) keep functions safe and predictable.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Every function has its own private room (scope)',
        paragraphs: [
          'A variable created inside a function exists only while that function is running. Once the function returns, its temporary boxes are cleaned up automatically.',
          'That means two different functions can both use a variable named `$total` without ever stepping on each other\'s toes.',
        ],
        codeExample: {
          caption: 'Two $total boxes that never interfere',
          code: `<?php

function addTax(int $amount): int {
    $total = $amount + 2;
    return $total;
}

$total = 100;
$afterTax = addTax($total);

echo "Outside total: $total";
echo "After tax: $afterTax";`,
          output: 'Outside total: 100\nAfter tax: 102',
        },
      },
      {
        heading: 'Small inline functions (closures)',
        paragraphs: [
          'Sometimes you want to store a tiny function inside a variable — for example, a rule like "add a fixed bonus." You can write an unnamed function with `function (...) { ... }`.',
          'Because every function has a private room, if an inline function needs a variable from outside, you invite that variable in explicitly with `use ($bonus)`.',
        ],
        codeExample: {
          caption: 'Inviting an outside variable with use (...)',
          code: `<?php

$bonus = 5;

$addBonus = function (int $score) use ($bonus): int {
    return $score + $bonus;
};

echo "Final score: " . $addBonus(40);`,
          output: 'Final score: 45',
        },
        callout: {
          kind: 'why',
          title: 'Why require `use ($bonus)`?',
          body: 'Making outside dependencies explicit lets you see at a single glance which extra values an inline function relies on — no hidden surprises!',
        },
      },
    ],
    exercise: {
      id: 'u03-l03',
      filename: 'multiplier.hphp',
      goal: 'Use `use ($factor)` inside `$multiply` so calling `$multiply(8)` prints `Result: 24`.',
      starterCode: `<?php

$factor = 3;

$multiply = function (int $value): int {
    return $value;
};

echo "Result: " . $multiply(8);`,
      solutionCode: `<?php

$factor = 3;

$multiply = function (int $value) use ($factor): int {
    return $value * $factor;
};

echo "Result: " . $multiply(8);`,
      expectedOutput: 'Result: 24',
      sampleOutput: 'Result: 8',
      hint: 'Add `use ($factor)` right after `(int $value)` and return `$value * $factor`.',
    },
    solutionWalkthrough: [
      '`$factor = 3;` lives outside the inline function.',
      'Adding `use ($factor)` brings a copy of `$factor` safely into the inline function\'s private room.',
      'Calling `$multiply(8)` multiplies `8 * 3` and prints `Result: 24`.',
    ],
    quiz: {
      id: 'u03-q3',
      question: 'Why does changing `$total` inside `addTax()` leave the outside `$total` unchanged?',
      options: [
        'Each function has its own private scope, so its local variables are separate.',
        'Because `echo` always prints the older value.',
        'Because numbers over 10 cannot be modified.',
      ],
      answer: 0,
      explanation:
        'Local scope protects the rest of your program from accidental changes inside helper functions.',
    },
  },
  {
    unitSlug: '03-functions',
    unitNum: 3,
    unitTitle: 'Functions & Organizing Code',
    unitSummary: UNIT_SUMMARY,
    slug: '04-recursion-and-composition',
    lessonNum: 4,
    title: 'Mini-App: Unit Converter Toolkit',
    summary:
      'Compose several small, single-purpose functions together to build a clean temperature and distance converter.',
    whyItMatters:
      'Professional programs are rarely one huge block of code. They are collections of small, clear functions that each do *one* job well and call one another like Lego bricks.',
    duration: '9 min',
    isMiniApp: true,
    explanation: [
      {
        heading: 'One job per function',
        paragraphs: [
          'Instead of mixing math formulas and screen printing together, we separate them cleanly:',
        ],
        bullets: [
          '`celsiusToFahrenheit(float $celsius): float` — only does the temperature math.',
          '`kilometersToMiles(float $kilometers): float` — only does the distance math.',
          '`printTripSummary(...)` — only formats and prints the final lines.',
        ],
        codeExample: {
          caption: 'Small helper functions calling each other cleanly',
          code: `<?php

function celsiusToFahrenheit(float $celsius): float {
    return ($celsius * 1.8) + 32.0;
}

echo "Water freezes at " . celsiusToFahrenheit(0.0) . " F";
echo "Water boils at " . celsiusToFahrenheit(100.0) . " F";`,
          output: 'Water freezes at 32 F\nWater boils at 212 F',
        },
      },
    ],
    miniAppSteps: [
      'Implement `celsiusToFahrenheit(float $celsius): float` using `($celsius * 1.8) + 32.0`.',
      'Implement `kilometersToMiles(float $kilometers): float` using `$kilometers * 0.62`.',
      'Call both functions inside `printTripSummary()` and display the city, temperature in both units, and distance in both units.',
      'Run the program and verify `20 C = 68 F` and `10 km = 6.2 miles`.',
    ],
    exercise: {
      id: 'u03-l04',
      filename: 'converter_toolkit.hphp',
      goal: 'Complete both conversion functions so the trip summary prints `20 C = 68 F` and `10 km = 6.2 miles`.',
      starterCode: `<?php

function celsiusToFahrenheit(float $celsius): float {
    return 0.0;
}

function kilometersToMiles(float $kilometers): float {
    return 0.0;
}

function printTripSummary(string $city, float $celsius, float $kilometers): void {
    $fahrenheit = celsiusToFahrenheit($celsius);
    $miles = kilometersToMiles($kilometers);

    echo "=== Trip to $city ===";
    echo "$celsius C = $fahrenheit F";
    echo "$kilometers km = $miles miles";
}

printTripSummary("Alpine Pass", 20.0, 10.0);`,
      solutionCode: `<?php

function celsiusToFahrenheit(float $celsius): float {
    return ($celsius * 1.8) + 32.0;
}

function kilometersToMiles(float $kilometers): float {
    return $kilometers * 0.62;
}

function printTripSummary(string $city, float $celsius, float $kilometers): void {
    $fahrenheit = celsiusToFahrenheit($celsius);
    $miles = kilometersToMiles($kilometers);

    echo "=== Trip to $city ===";
    echo "$celsius C = $fahrenheit F";
    echo "$kilometers km = $miles miles";
}

printTripSummary("Alpine Pass", 20.0, 10.0);`,
      expectedOutput: '20 C = 68 F\n10 km = 6.2 miles',
      sampleOutput: '=== Trip to Alpine Pass ===\n20 C = 0 F\n10 km = 0 miles',
      hint: 'Return `($celsius * 1.8) + 32.0;` in the first function and `$kilometers * 0.62;` in the second.',
    },
    solutionWalkthrough: [
      '`celsiusToFahrenheit` and `kilometersToMiles` each solve one tiny math problem and return a `float`.',
      '`printTripSummary` composes both tools together and focuses purely on showing readable output.',
      'Adding a second trip is now just one extra line: `printTripSummary("Coastline", 25.0, 50.0);`.',
    ],
    quiz: {
      id: 'u03-q4',
      question: 'Why is it better to keep math inside its own function instead of mixing it into `echo` lines?',
      options: [
        'You can reuse the formula anywhere and verify it easily without rewriting output text.',
        'Because `echo` stops working when functions exist.',
        'Because formulas only work in `float` files.',
      ],
      answer: 0,
      explanation:
        'Separating calculations from display makes code easier to read, test, and reuse as your programs grow.',
    },
  },
];
