import type { Lesson } from './types';

const UNIT_SUMMARY =
  'Start from absolute zero: learn what a program is, store information in memory, do math with readable code, and build your first mini-app.';

export const unit01: Lesson[] = [
  {
    unitSlug: '01-fundamentals',
    unitNum: 1,
    unitTitle: 'How Programs Work',
    unitSummary: UNIT_SUMMARY,
    slug: '01-hello-native',
    lessonNum: 1,
    title: 'Your First Program',
    summary:
      'Give the computer simple, exact instructions and watch it print your very first message on screen.',
    whyItMatters:
      'Computers cannot guess what you mean — they only follow written instructions in order, one line at a time. Writing even a two-line program teaches you the exact contract between a human and a computer.',
    duration: '5 min',
    explanation: [
      {
        heading: 'What is a program?',
        paragraphs: [
          'Think of a program like a cooking recipe written for a very fast, very literal helper. If you skip a step or write something ambiguous, the helper gets confused. When you write each step clearly, the computer follows it perfectly thousands of times without getting tired.',
          'Every HolyPHP program starts with `<?php` on the very first line. That opening marker tells the computer: "The instructions begin right here."',
        ],
        codeExample: {
          caption: 'The smallest complete HolyPHP program',
          code: `<?php

echo "Hello World";`,
          output: 'Hello World',
        },
      },
      {
        heading: 'How echo works (line by line)',
        paragraphs: [
          'The word `echo` tells the computer: "Show this text on the screen." Anything you place inside double quotes `"..."` is printed exactly as you wrote it.',
          'Every instruction ends with a semicolon `;`. Just like a period ends a sentence in English, a semicolon tells the computer where one instruction finishes and the next begins.',
          'In HolyPHP, each `echo` automatically starts a new line after printing, so two `echo` lines appear neatly one under the other.',
        ],
        codeExample: {
          caption: 'Two instructions run from top to bottom',
          code: `<?php

echo "Step 1: Open the oven.";
echo "Step 2: Bake for 12 minutes.";`,
          output: 'Step 1: Open the oven.\nStep 2: Bake for 12 minutes.',
        },
        callout: {
          kind: 'why',
          title: 'Why do quotes matter?',
          body: 'Without quotes, the computer would think the words `Hello` and `World` are commands it needs to understand. Quotes wrap characters together so the computer treats them as plain text to display.',
        },
      },
      {
        heading: 'Leave notes for humans with comments',
        paragraphs: [
          'Any line that starts with `//` is called a comment. The computer completely ignores comments when running your program — they exist purely to help you (or someone reading your code later) remember *why* a line is there.',
        ],
        codeExample: {
          caption: 'Comments explain intent without changing output',
          code: `<?php

// Greet the reader when the program starts.
echo "Hello World";

// Blank lines make programs easier to read.
echo "Nice to meet you!";`,
          output: 'Hello World\nNice to meet you!',
        },
      },
    ],
    exercise: {
      id: 'u01-l01',
      filename: 'hello.hphp',
      goal: 'Print `Hello World` on the first line, then add a second `echo` line that prints `I am learning HolyPHP.`',
      starterCode: `<?php

echo "Hello World";`,
      solutionCode: `<?php

// My very first HolyPHP program.
echo "Hello World";
echo "I am learning HolyPHP.";`,
      expectedOutput: 'Hello World\nI am learning HolyPHP.',
      sampleOutput: 'Hello World',
      hint: 'Add a second line below the first: `echo "I am learning HolyPHP.";` — remember the quotes and semicolon!',
    },
    solutionWalkthrough: [
      'Line 1 (`<?php`) tells HolyPHP where your program begins.',
      'Lines starting with `//` are ignored by the computer — they are notes for humans.',
      'The first `echo` prints `Hello World` and moves to a new line automatically.',
      'The second `echo` prints `I am learning HolyPHP.` right underneath.',
    ],
    quiz: {
      id: 'u01-q1',
      question: 'Why does a line like `echo "Hello World";` end with a semicolon `;`?',
      options: [
        'It marks the end of one instruction, like a period ends a sentence.',
        'It tells the computer to print a semicolon on the screen.',
        'It makes the program run faster on the internet.',
      ],
      answer: 0,
      explanation:
        'A semicolon marks where one instruction stops so the computer knows where the next instruction begins.',
    },
  },
  {
    unitSlug: '01-fundamentals',
    unitNum: 1,
    unitTitle: 'How Programs Work',
    unitSummary: UNIT_SUMMARY,
    slug: '02-variables-and-interpolation',
    lessonNum: 2,
    title: 'Storing Data in Memory (Variables)',
    summary:
      'Give names to pieces of information so your program can remember, reuse, and update them.',
    whyItMatters:
      'A program that only prints fixed text is like a printed flyer — it never changes. Variables let your program remember a user\'s name, a score, or a price in the computer\'s memory (RAM) and update it as things happen.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Think of memory as labeled boxes',
        paragraphs: [
          'Inside every computer is temporary working memory called RAM. Imagine a row of cardboard boxes. A **variable** is simply one of those boxes with a clear label stuck on the front so you can find what is inside later.',
          'In HolyPHP, every variable name starts with a dollar sign `$`. The `=` sign does NOT mean "is equal to" like in math class — it means **"store the value on the right inside the box on the left."**',
        ],
        codeExample: {
          caption: 'Creating labeled boxes in memory',
          code: `<?php

$playerName = "Maya";
$score = 10;

echo $playerName;
echo $score;`,
          output: 'Maya\n10',
        },
        callout: {
          kind: 'tip',
          title: 'Choose clear, full names',
          body: 'Prefer `$playerName` over `$p` or `$pn`. Computers do not care how long a name is, but *you* will immediately understand `$playerName` two weeks from now.',
        },
      },
      {
        heading: 'Updating what is inside a box',
        paragraphs: [
          'The word "variable" means "able to vary" (change). If you assign a new value to an existing variable, the old value is replaced inside that box.',
          'Just keep the same kind of value in the box: a box that starts with a whole number keeps whole numbers, and a box that starts with text keeps text. We will explore *why* in Unit 02.',
        ],
        codeExample: {
          caption: 'Replacing the value inside $score',
          code: `<?php

$score = 10;
echo $score;

$score = 25;
echo $score;`,
          output: '10\n25',
        },
      },
      {
        heading: 'Placing variables inside text',
        paragraphs: [
          'When you use double quotes `"..."`, you can drop a variable right inside the sentence and HolyPHP automatically swaps in its value. Programmers call this *interpolation*, which simply means "filling in a placeholder."',
          'If text touches the variable name with no space (for example `"s"` after `$item`), wrap the variable in curly braces like `{$item}` so HolyPHP knows where the name ends.',
        ],
        codeExample: {
          caption: 'Friendly sentences with double quotes vs literal single quotes',
          code: `<?php

$userName = "Maya";
$item = "book";

echo "Welcome back, $userName!";
echo "You borrowed 3 {$item}s.";
echo 'Single quotes keep $userName literally.';`,
          output: 'Welcome back, Maya!\nYou borrowed 3 books.\nSingle quotes keep $userName literally.',
        },
        callout: {
          kind: 'watch-out',
          title: 'Double quotes vs single quotes',
          body: 'Use double quotes `"..."` whenever you want `$name` replaced by its value. Use single quotes `\'...\'` when you want the exact characters `$name` shown as-is.',
        },
      },
    ],
    exercise: {
      id: 'u01-l02',
      filename: 'greeting.hphp',
      goal: 'Create a `$city` variable set to `"Zurich"`, update `$temperature` from `14` to `19`, and print `In Zurich it is now 19 degrees.`',
      starterCode: `<?php

$city = "London";
$temperature = 14;

echo "In $city it is now $temperature degrees.";`,
      solutionCode: `<?php

$city = "Zurich";
$temperature = 14;

// Later in the afternoon, the weather warms up.
$temperature = 19;

echo "In $city it is now $temperature degrees.";`,
      expectedOutput: 'In Zurich it is now 19 degrees.',
      sampleOutput: 'In London it is now 14 degrees.',
      hint: 'Change `$city` to `"Zurich"`, add a line `$temperature = 19;` before `echo`, and keep the `echo` sentence.',
    },
    solutionWalkthrough: [
      '`$city = "Zurich";` creates a box labeled `$city` storing the text `"Zurich"`.',
      '`$temperature = 14;` creates a box holding `14`.',
      '`$temperature = 19;` replaces the value inside `$temperature` with `19` before we print it.',
      'Inside double quotes, HolyPHP fills in `$city` and `$temperature` to produce the final sentence.',
    ],
    quiz: {
      id: 'u01-q2',
      question: 'What does `echo \'Hi, $name\';` print if `$name` is `"Lukas"`?',
      options: [
        'Hi, $name',
        'Hi, Lukas',
        'An error message',
      ],
      answer: 0,
      explanation:
        'Single quotes tell HolyPHP to print every character literally without swapping in variables.',
    },
  },
  {
    unitSlug: '01-fundamentals',
    unitNum: 1,
    unitTitle: 'How Programs Work',
    unitSummary: UNIT_SUMMARY,
    slug: '03-expressions-and-output',
    lessonNum: 3,
    title: 'Doing Math & Joining Text',
    summary:
      'Let the computer calculate answers for you and combine separate pieces of text cleanly.',
    whyItMatters:
      'A computer can do millions of calculations per second without making a single arithmetic mistake. Learning how to write clean calculations and glue text together lets you turn raw numbers into clear answers.',
    duration: '6 min',
    explanation: [
      {
        heading: 'How the computer calculates math',
        paragraphs: [
          'Symbols like `+` (add), `-` (subtract), `*` (multiply), and `/` (divide) are called **operators** — they simply tell the computer which action to perform on two values.',
          'Whenever you write `$total = $price + $shipping;`, the computer always works out the **right side first**, finds the final answer, and only *then* stores that answer in the box on the left.',
        ],
        codeExample: {
          caption: 'Simple, readable math with one step per line',
          code: `<?php

$ticketPrice = 12;
$guestCount = 4;

$totalCost = $ticketPrice * $guestCount;

echo "Total cost: $totalCost";`,
          output: 'Total cost: 48',
        },
        callout: {
          kind: 'tip',
          title: 'Use parentheses to make order crystal clear',
          body: 'Just like in school math, multiplication happens before addition. Use parentheses like `($apples + $pears) * 2` so both you and the computer agree immediately on what happens first.',
        },
      },
      {
        heading: 'Joining pieces of text together',
        paragraphs: [
          'To glue two pieces of text together, HolyPHP uses a dot `.`. This is helpful when you want to attach the result of a calculation or combine a first and last name cleanly.',
        ],
        codeExample: {
          caption: 'Gluing text and values with the dot operator',
          code: `<?php

$firstName = "Noah";
$lastName = "Keller";

$fullName = $firstName . " " . $lastName;

echo "Full name: " . $fullName;`,
          output: 'Full name: Noah Keller',
        },
      },
      {
        heading: 'Why blank lines matter',
        paragraphs: [
          'Putting every line tightly together makes even short programs hard to read. Group your code into small paragraphs separated by a blank line: **1. inputs**, **2. calculations**, and **3. output**.',
          'The computer ignores blank lines completely — they are a free gift to your future self.',
        ],
        codeExample: {
          caption: 'Inputs, calculation, and output separated by blank lines',
          code: `<?php

// 1. Gather the starting numbers.
$hoursWorked = 6;
$hourlyRate = 20;

// 2. Work out the result.
$paycheck = $hoursWorked * $hourlyRate;

// 3. Show the answer clearly.
echo "Hours worked: $hoursWorked";
echo "Total earned: $paycheck";`,
          output: 'Hours worked: 6\nTotal earned: 120',
        },
      },
    ],
    exercise: {
      id: 'u01-l03',
      filename: 'budget.hphp',
      goal: 'Calculate `$remainingBudget` as `$startingBudget - ($rent + $groceries)` and print `Remaining: 350`.',
      starterCode: `<?php

$startingBudget = 1200;
$rent = 650;
$groceries = 200;

$remainingBudget = 0;

echo "Remaining: " . $remainingBudget;`,
      solutionCode: `<?php

// Starting amounts for the month.
$startingBudget = 1200;
$rent = 650;
$groceries = 200;

// Add the two expenses first, then subtract from the budget.
$totalExpenses = $rent + $groceries;
$remainingBudget = $startingBudget - $totalExpenses;

echo "Remaining: " . $remainingBudget;`,
      expectedOutput: 'Remaining: 350',
      sampleOutput: 'Remaining: 0',
      hint: 'Compute `$totalExpenses = $rent + $groceries;` and then `$remainingBudget = $startingBudget - $totalExpenses;`.',
    },
    solutionWalkthrough: [
      'The first paragraph stores the three starting numbers in clearly named variables.',
      'Splitting `$totalExpenses = $rent + $groceries;` onto its own line keeps the math effortless to read.',
      'Subtracting `$totalExpenses` from `$startingBudget` gives `350`.',
      'The dot `.` glues `"Remaining: "` and `350` together before `echo` prints the line.',
    ],
    quiz: {
      id: 'u01-q3',
      question: 'In `$result = 4 + 2 * 3;`, what does the computer store inside `$result`?',
      options: [
        '10 — multiplication happens before addition.',
        '18 — it always goes strictly left to right.',
        '6 — it ignores the `4 +`.',
      ],
      answer: 0,
      explanation:
        'Just like standard math, `2 * 3` is computed first (`6`), then `4 + 6` gives `10`. Parentheses can override that order whenever you want.',
    },
  },
  {
    unitSlug: '01-fundamentals',
    unitNum: 1,
    unitTitle: 'How Programs Work',
    unitSummary: UNIT_SUMMARY,
    slug: '04-unit-check-cli',
    lessonNum: 4,
    title: 'Mini-App: Café Receipt Printer',
    summary:
      'Put everything from Unit 01 together to build a neat, readable receipt printer for a small coffee shop.',
    whyItMatters:
      'Reading rules only takes you halfway. Building a small, real-world program from scratch — even a simple receipt — shows you how inputs, clear step-by-step math, blank lines, and output fit together.',
    duration: '8 min',
    isMiniApp: true,
    explanation: [
      {
        heading: 'Designing before typing',
        paragraphs: [
          'Good programmers think for 30 seconds before writing a single line of code. For our café receipt, we can break the problem into three clear chunks:',
        ],
        bullets: [
          '**Inputs:** What did the customer order, how much is one cup, how many cups, and how much tip do they want to add?',
          '**Calculations:** Work out the subtotal (price times quantity) and then the final total (subtotal plus tip).',
          '**Output:** Print a tidy receipt with clear labels and divider lines.',
        ],
        callout: {
          kind: 'why',
          title: 'Why not write everything in one giant line?',
          body: 'Calculating `$subtotal` and `$finalTotal` in their own clearly named boxes makes bugs obvious. If a receipt ever looks wrong, you can print just `$subtotal` to see immediately where the mistake happened.',
        },
      },
      {
        heading: 'Sample divider and clean formatting',
        paragraphs: [
          'Simple text lines like `"---"` or `"----------------"` make terminal output much easier for a human customer to scan.',
        ],
        codeExample: {
          caption: 'A clean header for any receipt',
          code: `<?php

echo "=== Sunrise Cafe ===";
echo "Item: Tea x 2";
echo "--------------------";`,
          output: '=== Sunrise Cafe ===\nItem: Tea x 2\n--------------------',
        },
      },
    ],
    miniAppSteps: [
      'Keep the starting variables in the top section (`$drinkName`, `$pricePerCup`, `$cupCount`, `$tipAmount`).',
      'Calculate `$subtotal` by multiplying `$pricePerCup` by `$cupCount`.',
      'Calculate `$finalTotal` by adding `$tipAmount` to `$subtotal`.',
      'Print the receipt header, the item line, the subtotal, the tip, and `Total: 15.5` (with decimals matching `4.5 * 3 + 2.0`).',
    ],
    exercise: {
      id: 'u01-l04',
      filename: 'cafe_receipt.hphp',
      goal: 'Finish the calculations so the receipt prints the item line, `Subtotal: 13.5`, `Tip: 2`, and `Total: 15.5`.',
      starterCode: `<?php

// 1. Order details.
$drinkName = "Latte";
$pricePerCup = 4.5;
$cupCount = 3;
$tipAmount = 2.0;

// 2. Calculations (replace the 0s with real math).
$subtotal = 0.0;
$finalTotal = 0.0;

// 3. Receipt output.
echo "=== Sunrise Cafe ===";
echo "Item: $drinkName x $cupCount";
echo "--------------------";
echo "Subtotal: $subtotal";
echo "Tip: $tipAmount";
echo "Total: $finalTotal";`,
      solutionCode: `<?php

// 1. Order details.
$drinkName = "Latte";
$pricePerCup = 4.5;
$cupCount = 3;
$tipAmount = 2.0;

// 2. Calculations.
$subtotal = $pricePerCup * $cupCount;
$finalTotal = $subtotal + $tipAmount;

// 3. Receipt output.
echo "=== Sunrise Cafe ===";
echo "Item: $drinkName x $cupCount";
echo "--------------------";
echo "Subtotal: $subtotal";
echo "Tip: $tipAmount";
echo "Total: $finalTotal";`,
      expectedOutput: 'Subtotal: 13.5\nTip: 2\nTotal: 15.5',
      sampleOutput: '=== Sunrise Cafe ===\nItem: Latte x 3\n--------------------\nSubtotal: 0\nTip: 2\nTotal: 0',
      hint: 'Set `$subtotal = $pricePerCup * $cupCount;` and `$finalTotal = $subtotal + $tipAmount;`.',
    },
    solutionWalkthrough: [
      'Grouping the program into three labeled sections (Order details, Calculations, Receipt output) makes it easy to scan at a glance.',
      '`$pricePerCup * $cupCount` multiplies `4.5 * 3` to get `13.5` and saves it in `$subtotal`.',
      '`$subtotal + $tipAmount` adds `13.5 + 2.0` to get `15.5` and saves it in `$finalTotal`.',
      'Every `echo` line uses full, readable variable names inside double quotes so the final receipt reads like plain English.',
    ],
    quiz: {
      id: 'u01-q4',
      question: 'If a customer orders 5 lattes instead of 3, how many lines in our receipt program do you need to change?',
      options: [
        'Just 1 line (`$cupCount = 5;`) — the math updates automatically.',
        'Every single `echo` line at the bottom.',
        'You have to rewrite the whole file from scratch.',
      ],
      answer: 0,
      explanation:
        'Because `$subtotal` and `$finalTotal` are calculated from `$cupCount`, changing that single input updates the whole receipt automatically.',
    },
  },
];
