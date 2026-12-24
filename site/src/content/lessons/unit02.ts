import type { Lesson } from './types';

const UNIT_SUMMARY =
  'Understand how computers tell numbers from text, make smart decisions with if/else and match, repeat tasks with loops, and build a Grade Analyzer.';

export const unit02: Lesson[] = [
  {
    unitSlug: '02-types-control',
    unitNum: 2,
    unitTitle: 'Types & Making Decisions',
    unitSummary: UNIT_SUMMARY,
    slug: '01-static-types',
    lessonNum: 1,
    title: 'What Is a Type (and Why Computers Care)',
    summary:
      'Discover how computers store numbers, text, and yes/no answers — and how types protect you from silly mistakes.',
    whyItMatters:
      'Deep inside a computer, *everything* is just switches turned off (`0`) or on (`1`). A **type** is the label that tells the computer whether a group of 0s and 1s represents a number, a word, or a true/false answer.',
    duration: '6 min',
    explanation: [
      {
        heading: 'The four everyday types',
        paragraphs: [
          'Without types, a computer could not tell whether `01000001` means the number `65` or the capital letter `A`. Types solve that problem by giving every value a clear category.',
          'You only need four basic types to build almost any beginner program:',
        ],
        bullets: [
          '`int` — a whole number with no decimal point, like `7`, `0`, or `-12` (short for *integer*).',
          '`float` — a number with a decimal point, like `3.5` or `19.99`.',
          '`string` — plain text wrapped in quotes, like `"hello"` or `"Maya"`.',
          '`bool` — a simple yes/no switch: either `true` or `false` (named after mathematician George Boole).',
        ],
        codeExample: {
          caption: 'Four variables, four different types',
          code: `<?php

$age = 24;              // int (whole number)
$heightMeters = 1.75;   // float (decimal number)
$firstName = "Elena";   // string (text)
$isMember = true;       // bool (yes or no)

echo "$firstName is $age years old.";
echo "Height: $heightMeters m";
echo "Member: " . ($isMember ? "yes" : "no");`,
          output: 'Elena is 24 years old.\nHeight: 1.75 m\nMember: yes',
        },
      },
      {
        heading: 'Why HolyPHP checks types before running',
        paragraphs: [
          'Imagine asking someone: "What is 5 plus banana?" That makes no sense. In programs, mixing incompatible values — like storing text inside a box meant for a price — is one of the most common sources of bugs.',
          'HolyPHP remembers the type of every variable the moment you create it. If you accidentally try to put `"twenty"` into `$count` (which started as a whole number), HolyPHP stops and tells you right away before your program ever runs.',
        ],
        callout: {
          kind: 'why',
          title: 'Errors before running are a good thing',
          body: 'It can feel annoying when the editor highlights a type mistake, but it is actually saving you time. Fixing a clear message in two seconds beats hunting down a broken bill or crashed app after users see it.',
        },
      },
      {
        heading: 'Converting between types on purpose',
        paragraphs: [
          'Sometimes you genuinely *want* to switch a value from one type to another — for example turning a decimal like `9.8` into a whole number `9`. You do that explicitly by writing the target type in parentheses in front of the value.',
        ],
        codeExample: {
          caption: 'Explicitly turning a decimal into a whole number',
          code: `<?php

$exactScore = 9.8;
$wholeScore = (int) $exactScore;

$itemCount = 3;
$asDecimal = (float) $itemCount;

echo "Whole score: $wholeScore";
echo "As decimal: $asDecimal";`,
          output: 'Whole score: 9\nAs decimal: 3',
        },
      },
    ],
    exercise: {
      id: 'u02-l01',
      filename: 'types.hphp',
      goal: 'Convert `$rawPrice` (`19.95`) to a whole-dollar `int` using `(int)`, keep `$productName` as a `string`, and print `Notebook costs about 19 dollars.`',
      starterCode: `<?php

$productName = "Notebook";
$rawPrice = 19.95;

// Convert $rawPrice to a whole number.
$wholeDollars = 0;

echo "$productName costs about $wholeDollars dollars.";`,
      solutionCode: `<?php

$productName = "Notebook";
$rawPrice = 19.95;

// Explicit conversion drops the decimal part cleanly.
$wholeDollars = (int) $rawPrice;

echo "$productName costs about $wholeDollars dollars.";`,
      expectedOutput: 'Notebook costs about 19 dollars.',
      sampleOutput: 'Notebook costs about 0 dollars.',
      hint: 'Write `$wholeDollars = (int) $rawPrice;` so HolyPHP knows you intend to drop `.95`.',
    },
    solutionWalkthrough: [
      '`$productName` holds text (`string`), and `$rawPrice` holds a decimal number (`float`).',
      '`(int) $rawPrice` explicitly asks HolyPHP to convert `19.95` to the whole number `19` (note: it drops the decimal part rather than rounding).',
      'Printing `$productName` and `$wholeDollars` produces the exact target sentence.',
    ],
    quiz: {
      id: 'u02-q1',
      question: 'Which type is the best fit for storing whether a light switch is turned on or off?',
      options: [
        'bool (`true` or `false`)',
        'string (`"maybe"`)',
        'float (`1.5`)',
      ],
      answer: 0,
      explanation:
        'A `bool` can only ever be `true` or `false`, which makes impossible states (like `"maybe"`) completely unrepresentable.',
    },
  },
  {
    unitSlug: '02-types-control',
    unitNum: 2,
    unitTitle: 'Types & Making Decisions',
    unitSummary: UNIT_SUMMARY,
    slug: '02-branches-and-match',
    lessonNum: 2,
    title: 'Making Decisions (if, else, match)',
    summary:
      'Teach your program to check a condition and pick the right path automatically.',
    whyItMatters:
      'Real software reacts to situations: "If the password is correct, open the account; otherwise, show a warning." Without decision-making, a program would always do the exact same thing every time.',
    duration: '7 min',
    explanation: [
      {
        heading: 'Asking true-or-false questions',
        paragraphs: [
          'To make a decision, you first ask the computer a question whose answer is a `bool` (`true` or `false`). You compare two values using these symbols:',
        ],
        bullets: [
          '`==` — are they equal? (Notice two equals signs! One `=` *stores* a value; two `==` *compare* values.)',
          '`!=` — are they different?',
          '`>` and `<` — greater than / less than.',
          '`>=` and `<=` — greater than or equal / less than or equal.',
        ],
        codeExample: {
          caption: 'Choosing between two paths with if and else',
          code: `<?php

$temperature = 4;

if ($temperature < 5) {
    echo "Wear a warm jacket!";
} else {
    echo "A light sweater is fine.";
}`,
          output: 'Wear a warm jacket!',
        },
        callout: {
          kind: 'watch-out',
          title: 'One = stores, two == compare',
          body: '`$score = 10` puts `10` inside `$score`. `$score == 10` asks the question "is `$score` equal to `10`?" Mixing these up is a classic beginner surprise.',
        },
      },
      {
        heading: 'Handling several choices in order',
        paragraphs: [
          'When there are more than two possibilities, add `elseif` checks in the middle. The computer checks them from top to bottom and runs **only the first block** that matches.',
          'You can also combine two questions with `&&` (meaning "and": both must be true) or `||` (meaning "or": at least one must be true).',
        ],
        codeExample: {
          caption: 'Checking multiple options from top to bottom',
          code: `<?php

$age = 15;
$hasTicket = true;

if ($age >= 18 && $hasTicket) {
    echo "Adult entry allowed.";
} elseif ($age >= 12 && $hasTicket) {
    echo "Teen entry allowed.";
} else {
    echo "Please visit the ticket desk.";
}`,
          output: 'Teen entry allowed.',
        },
      },
      {
        heading: 'Clean value lookup with match',
        paragraphs: [
          'When you want to translate one exact value (like a day number or plan name) straight into another value, `match` is cleaner and shorter than a long chain of `if` / `elseif` blocks.',
        ],
        codeExample: {
          caption: 'Mapping a status code directly to a readable message',
          code: `<?php

$dayNumber = 3;

$dayName = match ($dayNumber) {
    1 => "Monday",
    2 => "Tuesday",
    3 => "Wednesday",
    default => "Another day",
};

echo "Today is $dayName.";`,
          output: 'Today is Wednesday.',
        },
      },
    ],
    exercise: {
      id: 'u02-l02',
      filename: 'ticket_price.hphp',
      goal: 'Use `if`, `elseif`, and `else` to set `$priceLabel`: under 12 is `"Child: 8"`, 12 to 64 is `"Adult: 15"`, and 65 or older is `"Senior: 10"`.',
      starterCode: `<?php

$visitorAge = 70;
$priceLabel = "";

if ($visitorAge < 12) {
    $priceLabel = "Child: 8";
} else {
    $priceLabel = "Adult: 15";
}

echo $priceLabel;`,
      solutionCode: `<?php

$visitorAge = 70;
$priceLabel = "";

if ($visitorAge < 12) {
    $priceLabel = "Child: 8";
} elseif ($visitorAge < 65) {
    $priceLabel = "Adult: 15";
} else {
    $priceLabel = "Senior: 10";
}

echo $priceLabel;`,
      expectedOutput: 'Senior: 10',
      sampleOutput: 'Adult: 15',
      hint: 'Add an `elseif ($visitorAge < 65)` branch for `"Adult: 15"`, and let the final `else` handle `"Senior: 10"`.',
    },
    solutionWalkthrough: [
      'First, the computer checks `$visitorAge < 12`. For `70`, that is `false`, so it moves on.',
      'Next, it checks `$visitorAge < 65`. That is also `false`, because we already know it is 12 or older.',
      'Finally, `else` catches every age of `65` or higher and assigns `"Senior: 10"`.',
    ],
    quiz: {
      id: 'u02-q2',
      question: 'When using `&&` (and), when is `$hasKey && $doorUnlocked` equal to `true`?',
      options: [
        'Only when BOTH `$hasKey` and `$doorUnlocked` are `true`.',
        'Whenever at least one of them is `true`.',
        'Only when both of them are `false`.',
      ],
      answer: 0,
      explanation:
        '`&&` means "both must be true." Use `||` ("or") when either one being true is enough.',
    },
  },
  {
    unitSlug: '02-types-control',
    unitNum: 2,
    unitTitle: 'Types & Making Decisions',
    unitSummary: UNIT_SUMMARY,
    slug: '03-loops',
    lessonNum: 3,
    title: 'Repeating Work (while & for)',
    summary:
      'Stop copying and pasting the same line — let a loop repeat instructions cleanly for you.',
    whyItMatters:
      'Humans hate repeating the same step 100 times; computers love it. Loops let you write an instruction once and ask the computer to repeat it until the job is done.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Counting with a for loop',
        paragraphs: [
          'A `for` loop is ideal when you know how many times you want to repeat. It has three tiny parts separated by semicolons inside parentheses:',
        ],
        bullets: [
          '**Start:** `$round = 1` — where the counter begins.',
          '**Keep going while:** `$round <= 4` — the question checked before every turn.',
          '**Step:** `$round = $round + 1` (short form: `$round++`) — how the counter changes after each turn.',
        ],
        codeExample: {
          caption: 'Counting from 1 to 4 without repeating echo four times',
          code: `<?php

for ($round = 1; $round <= 4; $round++) {
    echo "Round $round";
}`,
          output: 'Round 1\nRound 2\nRound 3\nRound 4',
        },
      },
      {
        heading: 'Repeating until a condition changes (while)',
        paragraphs: [
          'A `while` loop keeps running as long as its question answers `true`. Always make sure something inside the loop moves you closer to stopping — otherwise the loop would never end.',
        ],
        codeExample: {
          caption: 'Countdown using while',
          code: `<?php

$secondsLeft = 3;

while ($secondsLeft > 0) {
    echo "Launching in $secondsLeft...";
    $secondsLeft = $secondsLeft - 1;
}

echo "Lift off!";`,
          output: 'Launching in 3...\nLaunching in 2...\nLaunching in 1...\nLift off!',
        },
        callout: {
          kind: 'watch-out',
          title: 'Always make progress inside a while loop',
          body: 'If you forget `$secondsLeft = $secondsLeft - 1;`, `$secondsLeft` would stay `3` forever and the loop would never stop. The online playground also blocks endless loops for safety.',
        },
      },
      {
        heading: 'Skipping one turn or stopping early',
        paragraphs: [
          'Inside any loop, `continue` skips the rest of the current turn and jumps straight to the next one. `break` stops the loop completely right away.',
        ],
        codeExample: {
          caption: 'Skipping number 3 and stopping after 5',
          code: `<?php

for ($number = 1; $number <= 6; $number++) {
    if ($number == 3) {
        continue;
    }

    if ($number > 5) {
        break;
    }

    echo "Number: $number";
}`,
          output: 'Number: 1\nNumber: 2\nNumber: 4\nNumber: 5',
        },
      },
    ],
    exercise: {
      id: 'u02-l03',
      filename: 'sum_loop.hphp',
      goal: 'Use a `for` loop to add the numbers `1` through `5` into `$runningTotal`, then print `Sum: 15`.',
      starterCode: `<?php

$runningTotal = 0;

for ($number = 1; $number <= 5; $number++) {
    // Add $number to $runningTotal here.
}

echo "Sum: $runningTotal";`,
      solutionCode: `<?php

$runningTotal = 0;

for ($number = 1; $number <= 5; $number++) {
    $runningTotal = $runningTotal + $number;
}

echo "Sum: $runningTotal";`,
      expectedOutput: 'Sum: 15',
      sampleOutput: 'Sum: 0',
      hint: 'Inside the loop body, write `$runningTotal = $runningTotal + $number;`.',
    },
    solutionWalkthrough: [
      '`$runningTotal` starts at `0` before the loop begins so we have a clean box to accumulate into.',
      'On each turn, `$number` takes the values `1`, `2`, `3`, `4`, `5`.',
      'Adding `$number` to `$runningTotal` updates the total: `1 -> 3 -> 6 -> 10 -> 15`.',
      'After the loop finishes, `echo` prints the final sum once.',
    ],
    quiz: {
      id: 'u02-q3',
      question: 'What does `continue` do inside a loop?',
      options: [
        'It skips the rest of the current turn and starts the next turn.',
        'It shuts down the entire program immediately.',
        'It restarts the loop counter back to 1.',
      ],
      answer: 0,
      explanation:
        '`continue` skips only the current turn, whereas `break` exits the loop completely.',
    },
  },
  {
    unitSlug: '02-types-control',
    unitNum: 2,
    unitTitle: 'Types & Making Decisions',
    unitSummary: UNIT_SUMMARY,
    slug: '04-control-flow-challenge',
    lessonNum: 4,
    title: 'Mini-App: Score & Grade Analyzer',
    summary:
      'Combine types, decisions, and loops to inspect a group of test scores and produce a clear summary report.',
    whyItMatters:
      'Almost every real program follows this pattern: go through a set of values one by one, make a decision about each one, count what you find, and display a helpful summary.',
    duration: '10 min',
    isMiniApp: true,
    explanation: [
      {
        heading: 'How the analyzer works',
        paragraphs: [
          'We will look at 4 student scores stored one after another in a list (we will explore lists in full detail in Unit 04 — for now just know `[92, 74, 58, 86]` holds four numbers in order).',
          'Using a `foreach` loop, HolyPHP visits each `$score` one by one so we can decide its grade label and count how many students passed (`>= 60`).',
        ],
        codeExample: {
          caption: 'Preview: visiting each score in a list',
          code: `<?php

$scores = [92, 74, 58, 86];

foreach ($scores as $score) {
    echo "Checking score: $score";
}`,
          output: 'Checking score: 92\nChecking score: 74\nChecking score: 58\nChecking score: 86',
        },
      },
      {
        heading: 'Choosing the grade cleanly',
        paragraphs: [
          'Order matters in `if` / `elseif` chains. Always check the highest threshold first (`>= 90`), then `>= 80`, then `>= 60`, and finally let `else` handle anything below `60`.',
        ],
        callout: {
          kind: 'tip',
          title: 'Test your boundaries mentally',
          body: 'What happens if a score is exactly `60`? With `$score >= 60`, it earns `"C"` and counts as passed. With `>`, `60` would accidentally fail!',
        },
      },
    ],
    miniAppSteps: [
      'Start `$passedCount = 0;` and `$totalScore = 0;` before the loop.',
      'Loop over `$scores` with `foreach ($scores as $score)`.',
      'Inside the loop, add `$score` to `$totalScore` and decide `$grade`: `>= 90` is `"A"`, `>= 80` is `"B"`, `>= 60` is `"C"`, otherwise `"Needs practice"`.',
      'If `$score >= 60`, increase `$passedCount` by 1.',
      'After the loop, print `Passed: 3 of 4` and `Average: 77.5`.',
    ],
    exercise: {
      id: 'u02-l04',
      filename: 'grade_analyzer.hphp',
      goal: 'Complete the grade logic and counters so all four grades plus `Passed: 3 of 4` and `Average: 77.5` print cleanly.',
      starterCode: `<?php

$scores = [92, 74, 58, 86];

$passedCount = 0;
$totalScore = 0;

echo "=== Grade Report ===";

foreach ($scores as $score) {
    $totalScore = $totalScore + $score;

    // Pick a grade label for this score.
    $grade = "C";

    if ($score >= 60) {
        $passedCount = $passedCount + 1;
    }

    echo "Score $score -> $grade";
}

$studentCount = count($scores);
$averageScore = (float) $totalScore / (float) $studentCount;

echo "--------------------";
echo "Passed: $passedCount of $studentCount";
echo "Average: $averageScore";`,
      solutionCode: `<?php

$scores = [92, 74, 58, 86];

$passedCount = 0;
$totalScore = 0;

echo "=== Grade Report ===";

foreach ($scores as $score) {
    $totalScore = $totalScore + $score;
    $grade = "";

    if ($score >= 90) {
        $grade = "A";
    } elseif ($score >= 80) {
        $grade = "B";
    } elseif ($score >= 60) {
        $grade = "C";
    } else {
        $grade = "Needs practice";
    }

    if ($score >= 60) {
        $passedCount = $passedCount + 1;
    }

    echo "Score $score -> $grade";
}

$studentCount = count($scores);
$averageScore = (float) $totalScore / (float) $studentCount;

echo "--------------------";
echo "Passed: $passedCount of $studentCount";
echo "Average: $averageScore";`,
      expectedOutput: 'Score 92 -> A\nScore 74 -> C\nScore 58 -> Needs practice\nScore 86 -> B\n--------------------\nPassed: 3 of 4\nAverage: 77.5',
      sampleOutput: '=== Grade Report ===\nScore 92 -> C\nScore 74 -> C\nScore 58 -> C\nScore 86 -> C\n--------------------\nPassed: 3 of 4\nAverage: 77.5',
      hint: 'Replace `$grade = "C";` with an `if / elseif / elseif / else` block checking `>= 90`, `>= 80`, and `>= 60`.',
    },
    solutionWalkthrough: [
      'Before the loop, we prepare two counter boxes (`$passedCount` and `$totalScore`) starting at `0`.',
      'On every turn of `foreach`, `$totalScore` grows by the current score.',
      'The `if / elseif / else` chain maps `92 -> A`, `74 -> C`, `58 -> Needs practice`, and `86 -> B`.',
      'After the loop, `(float)` ensures decimal division gives `77.5` instead of dropping the `.5`.',
    ],
    quiz: {
      id: 'u02-q4',
      question: 'Why did we write `(float) $totalScore / (float) $studentCount` when computing the average?',
      options: [
        'To make sure the computer keeps the decimal part (`.5`) instead of rounding down to a whole number.',
        'Because `echo` cannot print whole numbers.',
        'To turn the number into text.',
      ],
      answer: 0,
      explanation:
        'Casting to `float` explicitly tells HolyPHP we want decimal division so `310 / 4` produces `77.5`.',
    },
  },
];
