import type { Lesson } from './types';

const UNIT_SUMMARY =
  'Turn your code into standalone native programs, organize multi-file projects, verify behavior with tests, share data using JSON, and build a Task Tracker.';

export const unit06: Lesson[] = [
  {
    unitSlug: '06-packages-apps',
    unitNum: 6,
    unitTitle: 'Real Programs & Data',
    unitSummary: UNIT_SUMMARY,
    slug: '01-projects-and-imports',
    lessonNum: 1,
    title: 'From One File to a Real Program',
    summary:
      'Now that you know how to write HolyPHP, see how it compiles straight into a fast standalone app on your own computer.',
    whyItMatters:
      'So far you have run code right inside your browser. When you install HolyPHP on your computer, you can split large apps into multiple files and build a single fast executable you can double-click or share.',
    duration: '6 min',
    visualizer: 'compilation-pipeline',
    explanation: [
      {
        heading: 'How your code becomes a native program',
        paragraphs: [
          'Computers cannot read English-like code directly — their processor (CPU) only understands simple binary instructions called *machine code*. HolyPHP translates your `.hphp` files straight into real machine code so your app starts instantly with no extra runtime needed.',
          'Click through the stages in the diagram above to watch source code travel all the way to a finished executable.',
        ],
      },
      {
        heading: 'Three everyday commands on your computer',
        paragraphs: [
          'Once you install the `hphp` command-line tool locally, three simple commands cover almost everything:',
        ],
        bullets: [
          '`hphp run app.hphp` — compiles and runs your program right away.',
          '`hphp build app.hphp -o app` — saves a standalone executable file you can run anytime.',
          '`hphp check app.hphp` — quickly checks for typos, type errors, or ownership conflicts without running your code.',
        ],
      },
      {
        heading: 'Splitting code into separate files with import',
        paragraphs: [
          'When a program grows past a couple of hundred lines, putting related functions in their own file keeps everything calm and organized. Use `import "./helpers.hphp";` to pull another file\'s functions and classes into your main file.',
          'A project folder also uses a small `hphp.yaml` file to remember the project name, entry file, and installed packages.',
        ],
        codeExample: {
          caption: 'A tidy multi-file entry point',
          code: `<?php

// On your computer, you can split helpers into another file:
// import "./math_helpers.hphp";

function formatVersion(string $appName, string $version): string {
    return "$appName v$version";
}

echo formatVersion("My First App", "1.0");`,
          output: 'My First App v1.0',
        },
      },
    ],
    exercise: {
      id: 'u06-l01',
      filename: 'project_info.hphp',
      goal: 'Complete `buildBanner()` so it returns `Project: Notes (v2.0)` and print it.',
      starterCode: `<?php

function buildBanner(string $name, string $version): string {
    return "";
}

echo buildBanner("Notes", "2.0");`,
      solutionCode: `<?php

function buildBanner(string $name, string $version): string {
    return "Project: $name (v$version)";
}

echo buildBanner("Notes", "2.0");`,
      expectedOutput: 'Project: Notes (v2.0)',
      sampleOutput: '',
      hint: 'Return `"Project: $name (v$version)"` inside `buildBanner()`.',
    },
    solutionWalkthrough: [
      '`buildBanner()` combines the project name and version string into a single consistent label.',
      'In a real project folder, helper functions like this live in their own file and get imported with `import`.',
    ],
    quiz: {
      id: 'u06-q1',
      question: 'Which command saves a standalone executable you can share or run later without compiling again?',
      options: [
        '`hphp build app.hphp -o app`',
        '`hphp check app.hphp`',
        '`echo "build";`',
      ],
      answer: 0,
      explanation:
        '`hphp build` writes a native executable file to disk so it can be run directly anytime.',
    },
  },
  {
    unitSlug: '06-packages-apps',
    unitNum: 6,
    unitTitle: 'Real Programs & Data',
    unitSummary: UNIT_SUMMARY,
    slug: '02-testing-library',
    lessonNum: 2,
    title: 'Proving Your Code Works (Automated Tests)',
    summary:
      'Write small self-checking tests so your program catches bugs for you automatically every time you edit it.',
    whyItMatters:
      'Changing one line of code can accidentally break something three features away. Automated tests re-check every promise in milliseconds so you can improve your code with confidence.',
    duration: '6 min',
    explanation: [
      {
        heading: 'What is a test?',
        paragraphs: [
          'A **test** is just a tiny piece of code that runs your function with a known input and checks whether the output matches what you expect. If it matches, it prints `PASS`; if not, it prints `FAIL` loudly so you catch the mistake right away.',
        ],
        codeExample: {
          caption: 'A simple helper that checks your expectations',
          code: `<?php

function assertEqual(int $actual, int $expected, string $testName): void {
    if ($actual == $expected) {
        echo "PASS: $testName";
    } else {
        echo "FAIL: $testName (expected $expected, got $actual)";
    }
}

function add(int $a, int $b): int {
    return $a + $b;
}

assertEqual(add(2, 3), 5, "adds positive numbers");
assertEqual(add(-1, 1), 0, "handles negative numbers");`,
          output: 'PASS: adds positive numbers\nPASS: handles negative numbers',
        },
        callout: {
          kind: 'tip',
          title: 'Test edge cases too',
          body: 'Do not only test the easy example like `2 + 3`. Always test tricky cases like `0`, negative numbers, or empty lists — that is where real bugs love to hide.',
        },
      },
    ],
    exercise: {
      id: 'u06-l02',
      filename: 'test_percent.hphp',
      goal: 'Fix `clampScore()` so scores below `0` become `0` and scores above `100` become `100`, making all three tests print `PASS`.',
      starterCode: `<?php

function assertEqual(int $actual, int $expected, string $name): void {
    if ($actual == $expected) {
        echo "PASS: $name";
    } else {
        echo "FAIL: $name (got $actual)";
    }
}

function clampScore(int $score): int {
    return $score;
}

assertEqual(clampScore(75), 75, "keeps normal score");
assertEqual(clampScore(-10), 0, "raises negative to 0");
assertEqual(clampScore(130), 100, "caps above 100");`,
      solutionCode: `<?php

function assertEqual(int $actual, int $expected, string $name): void {
    if ($actual == $expected) {
        echo "PASS: $name";
    } else {
        echo "FAIL: $name (got $actual)";
    }
}

function clampScore(int $score): int {
    if ($score < 0) {
        return 0;
    }

    if ($score > 100) {
        return 100;
    }

    return $score;
}

assertEqual(clampScore(75), 75, "keeps normal score");
assertEqual(clampScore(-10), 0, "raises negative to 0");
assertEqual(clampScore(130), 100, "caps above 100");`,
      expectedOutput: 'PASS: keeps normal score\nPASS: raises negative to 0\nPASS: caps above 100',
      sampleOutput: 'PASS: keeps normal score\nFAIL: raises negative to 0 (got -10)\nFAIL: caps above 100 (got 130)',
      hint: 'Add `if ($score < 0) { return 0; }` and `if ($score > 100) { return 100; }` before `return $score;`.',
    },
    solutionWalkthrough: [
      'The three tests immediately prove both boundary rules (`< 0` and `> 100`) as well as the normal case (`75`).',
      'Early returns keep `clampScore()` crystal clear and easy to audit at a glance.',
      'In local projects, HolyPHP\'s built-in `testing` library and `hphp test` command run whole folders of tests like this.',
    ],
    quiz: {
      id: 'u06-q2',
      question: 'Why do developers test values like `-10` and `130` instead of only `75`?',
      options: [
        'Bugs most often happen at boundaries and unexpected inputs.',
        'Because `75` cannot be tested in HolyPHP.',
        'To make the program file larger.',
      ],
      answer: 0,
      explanation:
        'Edge cases catch missing checks before real users ever encounter them.',
    },
  },
  {
    unitSlug: '06-packages-apps',
    unitNum: 6,
    unitTitle: 'Real Programs & Data',
    unitSummary: UNIT_SUMMARY,
    slug: '03-json-and-io',
    lessonNum: 3,
    title: 'Saving & Sharing Data (JSON)',
    summary:
      'Turn maps and lists into a universal text format that websites, phones, and servers can all read.',
    whyItMatters:
      'Variables vanish when a program stops. To save data or send it over the internet to another app, you convert it into a neat text format called **JSON**.',
    duration: '6 min',
    explanation: [
      {
        heading: 'What JSON looks like',
        paragraphs: [
          'JSON looks almost identical to the maps and lists you already learned in Unit 04! Turning a map or list into JSON text is called `json_encode()`. Reading JSON text back into data is called `json_decode()`.',
        ],
        codeExample: {
          caption: 'Converting a map to JSON text and back again',
          code: `<?php

$profile = [
    "name" => "Mia",
    "level" => 5,
];

$jsonText = json_encode($profile);
echo "As JSON: $jsonText";

$loaded = json_decode($jsonText, true);
echo "Loaded name: " . $loaded["name"];`,
          output: 'As JSON: {"name":"Mia","level":5}\nLoaded name: Mia',
        },
        callout: {
          kind: 'why',
          title: 'Why pass `true` to json_decode?',
          body: 'Passing `true` as the second input tells HolyPHP to turn JSON objects back into regular key-value maps so you can read fields cleanly with `$loaded["name"]`.',
        },
      },
    ],
    exercise: {
      id: 'u06-l03',
      filename: 'json_roundtrip.hphp',
      goal: 'Encode `$settings` into JSON with `json_encode()`, decode it back into `$parsed` with `json_decode(..., true)`, and print `Theme: dark`.',
      starterCode: `<?php

$settings = [
    "theme" => "dark",
    "notifications" => true,
];

$jsonText = json_encode($settings);
echo "Saved: $jsonText";

// Decode $jsonText back into a map and print the theme.
echo "Theme: unknown";`,
      solutionCode: `<?php

$settings = [
    "theme" => "dark",
    "notifications" => true,
];

$jsonText = json_encode($settings);
echo "Saved: $jsonText";

$parsed = json_decode($jsonText, true);
echo "Theme: " . $parsed["theme"];`,
      expectedOutput: 'Saved: {"theme":"dark","notifications":true}\nTheme: dark',
      sampleOutput: 'Saved: {"theme":"dark","notifications":true}\nTheme: unknown',
      hint: 'Write `$parsed = json_decode($jsonText, true);` and print `"Theme: " . $parsed["theme"];`.',
    },
    solutionWalkthrough: [
      '`json_encode($settings)` converts the map into a single universal text string.',
      '`json_decode($jsonText, true)` reconstructs the map from that text string.',
      'Reading `$parsed["theme"]` proves the data survived the round trip intact.',
    ],
    quiz: {
      id: 'u06-q3',
      question: 'What is JSON mainly used for?',
      options: [
        'Representing structured data as text so apps can save it or send it between computers.',
        'Painting colors on a monitor.',
        'Replacing the computer\'s CPU.',
      ],
      answer: 0,
      explanation:
        'JSON is a lightweight, universal text format shared across almost every programming language and web API.',
    },
  },
  {
    unitSlug: '06-packages-apps',
    unitNum: 6,
    unitTitle: 'Real Programs & Data',
    unitSummary: UNIT_SUMMARY,
    slug: '04-capstone-task-tracker',
    lessonNum: 4,
    title: 'Final Mini-App: Complete Task Tracker',
    summary:
      'Bring together everything you learned across all 6 units to build a clean, self-tested Task Tracker with JSON export.',
    whyItMatters:
      'You started this book learning how to print `Hello World`. Now you can model real tasks with classes, store them in a list, count progress with loops, export them as JSON, and verify your math with a test!',
    duration: '12 min',
    isMiniApp: true,
    explanation: [
      {
        heading: 'Blueprint of our Task Tracker',
        paragraphs: [
          'Every concept from the book plays a clear role in this mini-app:',
        ],
        bullets: [
          '**Class (`Task`)** — stores a `$title` (`string`) and `$done` (`bool`) with a `markDone()` method.',
          '**List (`$tasks`)** — holds all `Task` items in order.',
          '**Function (`countCompleted`)** — loops through the list and counts how many tasks are done.',
          '**JSON export (`json_encode`)** — saves a summary report ready to share or store.',
          '**Self-test** — proves the completed count matches `2` automatically.',
        ],
      },
    ],
    miniAppSteps: [
      'Finish `Task::markDone(): void` by setting `$this->done = true;`.',
      'Finish `countCompleted([Task] $tasks): int` by looping with `foreach` and counting tasks where `$task->done` is `true`.',
      'Mark the first two tasks complete, print the full checklist (`[x]` / `[ ]`), print the summary JSON, and verify `PASS: completed count is 2`.',
    ],
    exercise: {
      id: 'u06-l04',
      filename: 'task_tracker.hphp',
      goal: 'Complete `markDone()` and `countCompleted()` so 2 of 3 tasks show `[x]`, JSON prints `"done":2`, and the self-test prints `PASS: completed count is 2`.',
      starterCode: `<?php

class Task {
    public string $title;
    public bool $done;

    public function __construct(string $title) {
        $this->title = $title;
        $this->done = false;
    }

    public function markDone(): void {
        // Mark this task as finished.
    }
}

function countCompleted([Task] $tasks): int {
    $completed = 0;

    foreach ($tasks as $task) {
        // Increase $completed when $task->done is true.
    }

    return $completed;
}

$first = new Task("Learn variables");
$second = new Task("Write functions");
$third = new Task("Build an app");

$first->markDone();
$second->markDone();

$tasks = [$first, $second, $third];

echo "=== Task Tracker ===";
foreach ($tasks as $task) {
    $box = $task->done ? "[x]" : "[ ]";
    echo "$box " . $task->title;
}

$doneCount = countCompleted($tasks);
$totalCount = count($tasks);

$report = [
    "done" => $doneCount,
    "total" => $totalCount,
];
echo "JSON: " . json_encode($report);

if ($doneCount == 2) {
    echo "PASS: completed count is 2";
} else {
    echo "FAIL: expected 2, got $doneCount";
}`,
      solutionCode: `<?php

class Task {
    public string $title;
    public bool $done;

    public function __construct(string $title) {
        $this->title = $title;
        $this->done = false;
    }

    public function markDone(): void {
        $this->done = true;
    }
}

function countCompleted([Task] $tasks): int {
    $completed = 0;

    foreach ($tasks as $task) {
        if ($task->done) {
            $completed = $completed + 1;
        }
    }

    return $completed;
}

$first = new Task("Learn variables");
$second = new Task("Write functions");
$third = new Task("Build an app");

$first->markDone();
$second->markDone();

$tasks = [$first, $second, $third];

echo "=== Task Tracker ===";
foreach ($tasks as $task) {
    $box = $task->done ? "[x]" : "[ ]";
    echo "$box " . $task->title;
}

$doneCount = countCompleted($tasks);
$totalCount = count($tasks);

$report = [
    "done" => $doneCount,
    "total" => $totalCount,
];
echo "JSON: " . json_encode($report);

if ($doneCount == 2) {
    echo "PASS: completed count is 2";
} else {
    echo "FAIL: expected 2, got $doneCount";
}`,
      expectedOutput: '[x] Learn variables\n[x] Write functions\n[ ] Build an app\nJSON: {"done":2,"total":3}\nPASS: completed count is 2',
      sampleOutput: '=== Task Tracker ===\n[ ] Learn variables\n[ ] Write functions\n[ ] Build an app\nJSON: {"done":0,"total":3}\nFAIL: expected 2, got 0',
      hint: 'Set `$this->done = true;` in `markDone()`, and add `if ($task->done) { $completed = $completed + 1; }` inside the `foreach` loop.',
    },
    solutionWalkthrough: [
      '`Task` bundles each task\'s title and completion switch (`bool`) together.',
      '`markDone()` updates `$this->done` cleanly so callers do not have to manipulate fields directly.',
      '`countCompleted()` loops through every task in `$tasks` and counts how many are finished.',
      'Finally, `json_encode($report)` creates a shareable summary and the check at the bottom confirms our math equals `2`.',
    ],
    quiz: {
      id: 'u06-q4',
      question: 'If you add `$third->markDone();`, what will the JSON summary print?',
      options: [
        '`{"done":3,"total":3}`',
        '`{"done":2,"total":3}`',
        '`{"done":0,"total":4}`',
      ],
      answer: 0,
      explanation:
        'All three tasks would have `$done = true`, so `countCompleted()` would return `3` out of `3`.',
    },
  },
];
