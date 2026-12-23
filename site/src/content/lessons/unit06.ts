import type { Lesson } from './types';

export const unit06: Lesson[] = [
  {
    unitSlug: '06-packages-apps',
    unitNum: 6,
    unitTitle: 'Packages & Applications',
    unitSummary:
      'Scaffold real projects with hphp.yaml, verify behavior with the bundled testing library, exchange JSON and CLI output, and assemble a complete task tracker.',
    slug: '01-projects-and-imports',
    lessonNum: 1,
    title: 'Projects and Imports',
    summary:
      'Create structured projects with hphp create, manage dependencies in hphp.yaml, and import bundled libraries with zero setup.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Project layout and hphp.yaml',
        paragraphs: [
          'Single scripts run directly with `hphp run app.hphp`. Once a program grows past one file or needs dependencies, scaffold a project folder with `hphp create my-app` (templates: `console`, `web`, `lib`, `empty`).',
          'A project folder is anchored by `hphp.yaml` (manifest of entry point, metadata, and dependency constraints) and `hphp.lock` (resolved versions). Inside that folder, `hphp run`, `hphp build`, `hphp check`, and `hphp test` automatically pick up the project entry and tests.'
        ],
        bullets: [
          '`hphp create demo -t console --yes` creates a runnable CLI project non-interactively.',
          '`hphp install <pkg>` adds a dependency to `hphp.yaml` and updates `hphp.lock` (`--dev` for dev dependencies).',
          '`hphp deps`, `hphp update`, and `hphp remove <pkg>` manage installed packages.'
        ]
      },
      {
        heading: 'Bundled libraries vs registry packages',
        paragraphs: [
          'Nine essential libraries are embedded directly in the `hphp` compiler binary: `http`, `async`, `testing`, `cli`, `thread`, `dotenv`, `websocket`, `html`, and `ide`. Any file can load them with `import "cli";` or `import "testing";` — even outside a project folder.',
          'All other official or community libraries (such as `csv`, `yaml`, or `test`) live on the package registry and must be installed first with `hphp install <pkg>`.'
        ],
        bullets: [
          'Bundled imports (`import "cli";`, `import "testing";`) work offline with zero downloads.',
          'Local source files import by path relative to the project.',
          'Run `hphp pkg search <query>` to discover registry packages before installing.'
        ]
      }
    ],
    comparisons: {
      holyphp: `// CLI workflow
// hphp create tracker -t console --yes
// hphp install csv
// hphp run
// hphp test

<?php
import "cli";
$args = cli_parse(["build", "--out=dist", "-v"]);
println($args->arg(0) . " -> " . $args->get("out", "build"));`,
      python: `# CLI workflow
# uv init tracker
# uv add click
# uv run python main.py
# uv run pytest`,
      php: `// CLI workflow
// composer init
// composer require symfony/console
// php bin/app.php
// ./vendor/bin/phpunit`,
      note: 'HolyPHP replaces separate runtime, package manager, formatter, and test runner tools with a single `hphp` binary.'
    },
    exercise: {
      id: 'u06-l01',
      filename: 'cli_import.hphp',
      goal: 'Import the bundled `cli` library, parse `["deploy", "--env=prod", "-v"]` with `cli_parse`, and print the command, environment, and verbose flag state.',
      starterCode: `<?php
// TODO: import the bundled "cli" library

// TODO: parse ["deploy", "--env=prod", "-v"] with cli_parse(...)
$cmd = "";
$env = "";
$verbose = false;

println("cmd={$cmd} env={$env} verbose=" . ($verbose ? "yes" : "no"));
`,
      solutionCode: `<?php
import "cli";

$args = cli_parse(["deploy", "--env=prod", "-v"]);
$cmd = $args->arg(0, "help");
$env = $args->get("env", "dev");
$verbose = $args->has("v");

println("cmd={$cmd} env={$env} verbose=" . ($verbose ? "yes" : "no"));
`,
      expectedOutput: 'cmd=deploy env=prod verbose=yes',
      sampleOutput: 'cmd= env= verbose=no',
      hint: 'Add `import "cli";`, call `$args = cli_parse(["deploy", "--env=prod", "-v"]);`, then read `$args->arg(0, "help")`, `$args->get("env", "dev")`, and `$args->has("v")`.'
    },
    quiz: {
      id: 'u06-q1',
      question: 'Which library is bundled inside the `hphp` binary and works without running `hphp install`?',
      options: [
        '`testing` (`import "testing";`)',
        '`test` (`import "test";` with `assert_eq`)',
        'Every package on the community registry'
      ],
      answer: 0,
      explanation: 'Nine libraries — including `testing`, `cli`, `http`, and `async` — are embedded in the `hphp` binary. `test` is a separate registry package installed via `hphp install test`.'
    }
  },
  {
    unitSlug: '06-packages-apps',
    unitNum: 6,
    unitTitle: 'Packages & Applications',
    unitSummary:
      'Scaffold real projects with hphp.yaml, verify behavior with the bundled testing library, exchange JSON and CLI output, and assemble a complete task tracker.',
    slug: '02-testing-library',
    lessonNum: 2,
    title: 'Testing Library',
    summary:
      'Write fast, readable unit tests using the bundled testing library and run them with hphp test.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Zero-install unit tests with import "testing"',
        paragraphs: [
          'The bundled `testing` library gives you a `Test` runner class designed for `hphp test`. Instantiate `$t = new Test("suite name");`, record assertions, and finish with `$t->done();`.',
          'Each assertion prints `ok` or `FAIL` with expected and actual values so `hphp test -v` points straight at regressions. When any check fails, `$t->done()` exits with status code `1` so CI and `hphp test` mark the file failed.'
        ],
        bullets: [
          '`$t->equal($actual, $expected, "label")` checks loose equality (`==`), including arrays.',
          '`$t->same($actual, $expected, "label")` checks strict equality (`===`) including type.',
          '`$t->isTrue`, `$t->isFalse`, `$t->contains`, `$t->near`, `$t->count`, `$t->throws`, and `$t->noThrow` cover common cases.'
        ],
        codeNote:
          'Need standalone `assert_eq()` helpers instead of the `Test` class? Install the separate registry package with `hphp install test` and use `import "test";`.'
      },
      {
        heading: 'Organizing tests under tests/*.hphp',
        paragraphs: [
          'In a project with `hphp.yaml`, `hphp test` discovers and runs every `tests/*.hphp` file. Pass a substring filter (`hphp test clamp`) to run one area, `--verbose` (`-v`) to stream every `ok`/`FAIL` line, or `--watch` to re-run automatically on file changes.',
          'Keep assertions small and specific: group related checks with `$t->section("edge cases")` and write labels that explain the expected contract rather than repeating the code.'
        ]
      }
    ],
    comparisons: {
      holyphp: `<?php
import "testing";

function add(int $a, int $b): int {
    return $a + $b;
}

$t = new Test("math");
$t->equal(add(2, 3), 5, "adds positive ints");
$t->same(add(0, 0), 0, "keeps int type");
$t->done();`,
      python: `def add(a: int, b: int) -> int:
    return a + b

def test_math():
    assert add(2, 3) == 5
    assert isinstance(add(0, 0), int)`,
      note: 'Because `testing` is bundled in the compiler, every HolyPHP project can run unit tests before installing a single external package.'
    },
    exercise: {
      id: 'u06-l02',
      filename: 'clamp_test.hphp',
      goal: 'Implement `clamp(int $v, int $min, int $max): int` and add assertions with `new Test("clamp")` covering below-min, in-range, and above-max values.',
      starterCode: `<?php
import "testing";

function clamp(int $v, int $min, int $max): int {
    // TODO: clamp $v into [$min, $max]
    return $v;
}

$t = new Test("clamp");
$t->equal(clamp(5, 0, 10), 5, "keeps in-range value");
// TODO: assert clamp(-3, 0, 10) == 0 and clamp(15, 0, 10) == 10
$t->done();
`,
      solutionCode: `<?php
import "testing";

function clamp(int $v, int $min, int $max): int {
    if ($v < $min) {
        return $min;
    }
    if ($v > $max) {
        return $max;
    }
    return $v;
}

$t = new Test("clamp");
$t->equal(clamp(5, 0, 10), 5, "keeps in-range value");
$t->equal(clamp(-3, 0, 10), 0, "clamps below min");
$t->equal(clamp(15, 0, 10), 10, "clamps above max");
$t->done();
`,
      expectedOutput: 'clamp: 3 passed, 0 failed',
      sampleOutput: 'ok   keeps in-range value\n\nclamp: 1 passed, 0 failed',
      hint: 'Return `$min` when `$v < $min` and `$max` when `$v > $max`, then add two `$t->equal(...)` checks before `$t->done();`.'
    },
    quiz: {
      id: 'u06-q2',
      question: 'What does `$t->done()` do at the end of a `Test` file when one or more assertions failed?',
      options: [
        'Silently ignores failures and returns `true`',
        'Prints the summary and exits with code `1` so `hphp test` fails',
        'Retries the failing assertions three times'
      ],
      answer: 1,
      explanation: '`done()` prints `name: X passed, Y failed` and calls `exit(1)` whenever `$this->failed > 0`, allowing `hphp test` and CI pipelines to detect failures.'
    }
  },
  {
    unitSlug: '06-packages-apps',
    unitNum: 6,
    unitTitle: 'Packages & Applications',
    unitSummary:
      'Scaffold real projects with hphp.yaml, verify behavior with the bundled testing library, exchange JSON and CLI output, and assemble a complete task tracker.',
    slug: '03-json-and-io',
    lessonNum: 3,
    title: 'JSON and Output',
    summary:
      'Decode and encode structured JSON payloads, format readable terminal output, and understand HolyPHP\'s I/O primitives.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Round-tripping JSON with json_decode and json_encode',
        paragraphs: [
          '`json_decode($raw)` parses JSON objects into associative maps, JSON arrays into lists, and scalars into matching HolyPHP values (returning `null` on invalid JSON). The optional second `$assoc` parameter from PHP is accepted and ignored — objects always decode as maps.',
          '`json_encode($value, $flags)` serializes arrays, maps, and scalars back to JSON. Combine formatting flags with `|`: `JSON_PRETTY_PRINT`, `JSON_UNESCAPED_SLASHES`, `JSON_NUMERIC_CHECK`, and `JSON_FORCE_OBJECT`.'
        ],
        bullets: [
          'Guard decoded payloads before indexing deeply: check `$data !== null`.',
          'Use `JSON_UNESCAPED_SLASHES` when printing URLs or file paths cleanly.',
          'Combine `JSON_PRETTY_PRINT | JSON_UNESCAPED_SLASHES` for human-readable CLI output.'
        ]
      },
      {
        heading: 'Terminal formatting and file I/O',
        paragraphs: [
          'For command-line tools, pair `println` and `sprintf` with bundled `cli` helpers like `cli_table($headers, $rows)` and `cli_progress($done, $total)`. Use `input()` for interactive stdin prompts when running directly in a terminal.',
          'For local persistence, HolyPHP also ships `file_get_contents`, `file_put_contents`, and built-in SQLite helpers — ideal for small CLI utilities that store state on disk.'
        ],
        bullets: [
          '`sprintf("%-8s %3d%%", $label, $pct)` aligns fixed-width columns.',
          '`cli_table(["name", "status"], $rows)` renders clean ASCII tables with zero external packages.',
          'Keep JSON serialization pure so business logic can be unit-tested without touching the filesystem.'
        ]
      }
    ],
    comparisons: {
      holyphp: `<?php
$raw = '{"app":"holyphp","port":8080,"tags":["cli","fast"]}';
$cfg = json_decode($raw);
if ($cfg !== null) {
    $cfg["env"] = "prod";
    println(json_encode($cfg, JSON_UNESCAPED_SLASHES));
}`,
      python: `import json

raw = '{"app":"holyphp","port":8080,"tags":["cli","fast"]}'
cfg = json.loads(raw)
cfg["env"] = "prod"
print(json.dumps(cfg, separators=(",", ":")))`,
      php: `<?php
$raw = '{"app":"holyphp","port":8080,"tags":["cli","fast"]}';
$cfg = json_decode($raw, true);
if ($cfg !== null) {
    $cfg["env"] = "prod";
    echo json_encode($cfg, JSON_UNESCAPED_SLASHES), "\\n";
}`,
      note: 'In HolyPHP, `json_decode` always returns maps for JSON objects, so you do not need PHP\'s second `true` flag.'
    },
    exercise: {
      id: 'u06-l03',
      filename: 'config_json.hphp',
      goal: 'Decode the JSON string, raise `retries` to `3`, add `"url" => "https://holyphp.org/docs"`, and print compact JSON with unescaped slashes.',
      starterCode: `<?php
$raw = '{"service":"sync","retries":1}';

// TODO: decode $raw into $cfg
$cfg = [];

// TODO: set retries to 3 and url to "https://holyphp.org/docs"

// TODO: encode with JSON_UNESCAPED_SLASHES
println("");
`,
      solutionCode: `<?php
$raw = '{"service":"sync","retries":1}';

$cfg = json_decode($raw);
if ($cfg !== null) {
    $cfg["retries"] = 3;
    $cfg["url"] = "https://holyphp.org/docs";
    println(json_encode($cfg, JSON_UNESCAPED_SLASHES));
}
`,
      expectedOutput: '{"service":"sync","retries":3,"url":"https://holyphp.org/docs"}',
      sampleOutput: '',
      hint: 'Call `$cfg = json_decode($raw);`, update `$cfg["retries"]` and `$cfg["url"]`, and print `json_encode($cfg, JSON_UNESCAPED_SLASHES)`.'
    },
    quiz: {
      id: 'u06-q3',
      question: 'Which flag keeps `https://example.com/a` from being escaped as `https:\\/\\/example.com\\/a` in `json_encode`?',
      options: [
        '`JSON_PRETTY_PRINT`',
        '`JSON_UNESCAPED_SLASHES`',
        '`JSON_FORCE_OBJECT`'
      ],
      answer: 1,
      explanation: '`JSON_UNESCAPED_SLASHES` leaves forward slashes literal, which makes URLs and paths much easier to read in CLI output.'
    }
  },
  {
    unitSlug: '06-packages-apps',
    unitNum: 6,
    unitTitle: 'Packages & Applications',
    unitSummary:
      'Scaffold real projects with hphp.yaml, verify behavior with the bundled testing library, exchange JSON and CLI output, and assemble a complete task tracker.',
    slug: '04-capstone-task-tracker',
    lessonNum: 4,
    title: 'Capstone: Task Tracker',
    summary:
      'Combine enums, classes, match, array pipelines, JSON encoding, and bundled testing assertions into a working task tracker report.',
    duration: '12 min',
    explanation: [
      {
        heading: 'Designing a small, testable domain model',
        paragraphs: [
          'Good CLI programs separate data modeling from output formatting. In this capstone, `enum TaskStatus` restricts each task to `Todo`, `Doing`, or `Done`, `class Task` holds the typed fields, and `status_label()` maps the enum with `match`.',
          'Converting a `Task` into a plain map via `to_record()` keeps `json_encode` trivial and decoupled from class internals.'
        ],
        bullets: [
          'Use `enum TaskStatus` + `match` so invalid statuses cannot exist.',
          'Expose `pub function is_done(): bool` so filtering reads like English.',
          'Return a plain map from `to_record()` for clean JSON output.'
        ]
      },
      {
        heading: 'Aggregating stats and verifying invariants',
        paragraphs: [
          'Once tasks are modeled, summary functions become short pipelines: count completed items with `array_filter`, compute `completion_percent(int $done, int $total): int` guarding against division by zero, and encode the summary map with `json_encode`.',
          'Finishing with a compact `new Test("tracker")` check verifies the empty-list edge case and exact report numbers right alongside the output.'
        ],
        bullets: [
          'Guard `if ($total <= 0) { return 0; }` before dividing.',
          'Use `intval(($done * 100) / $total)` for deterministic integer percentages.',
          'Verify both the normal report and the `0/0` edge case with `$t->equal(...)`.'
        ]
      }
    ],
    comparisons: {
      holyphp: `<?php
enum TaskStatus {
    Todo;
    Done;
}

class Task {
    pub string $title = "";
    pub TaskStatus $status = TaskStatus::Todo;

    pub function __construct(string $title, TaskStatus $status) {
        $this->title = $title;
        $this->status = $status;
    }

    pub function is_done(): bool {
        return $this->status == TaskStatus::Done;
    }
}`,
      python: `from dataclasses import dataclass
from enum import Enum

class TaskStatus(Enum):
    TODO = "todo"
    DONE = "done"

@dataclass
class Task:
    title: str
    status: TaskStatus

    def is_done(self) -> bool:
        return self.status == TaskStatus.DONE`,
      note: 'In HolyPHP, the same single-file model compiles to a fast native binary and runs self-checks through the bundled `testing` library.'
    },
    exercise: {
      id: 'u06-l04',
      filename: 'task_tracker.hphp',
      goal: 'Complete `status_label` and `completion_percent`, emit the JSON summary line for the 4 sample tasks, and pass all `Test` assertions.',
      starterCode: `<?php
import "testing";

enum TaskStatus {
    Todo;
    Doing;
    Done;
}

class Task {
    pub string $title = "";
    pub TaskStatus $status = TaskStatus::Todo;

    pub function __construct(string $title, TaskStatus $status) {
        $this->title = $title;
        $this->status = $status;
    }

    pub function is_done(): bool {
        return $this->status == TaskStatus::Done;
    }
}

function status_label(TaskStatus $s): string {
    // TODO: return "todo", "doing", or "done" using match
    return "todo";
}

function completion_percent(int $done, int $total): int {
    // TODO: return 0 when $total <= 0, else intval(($done * 100) / $total)
    return 0;
}

$tasks = [
    new Task("Design schema", TaskStatus::Done),
    new Task("Write parser", TaskStatus::Done),
    new Task("Add CLI flags", TaskStatus::Doing),
    new Task("Publish release", TaskStatus::Todo),
];

$doneTasks = array_filter($tasks, fn(Task $task): bool => $task->is_done());
$total = count($tasks);
$done = count($doneTasks);
$pct = completion_percent($done, $total);

$report = [
    "total" => $total,
    "done" => $done,
    "percent" => $pct,
    "next" => status_label($tasks[2]->status),
];
println(json_encode($report));

$t = new Test("tracker");
$t->equal($pct, 50, "half complete");
$t->equal(completion_percent(0, 0), 0, "empty list is 0 percent");
$t->equal(status_label(TaskStatus::Doing), "doing", "doing label");
$t->done();
`,
      solutionCode: `<?php
import "testing";

enum TaskStatus {
    Todo;
    Doing;
    Done;
}

class Task {
    pub string $title = "";
    pub TaskStatus $status = TaskStatus::Todo;

    pub function __construct(string $title, TaskStatus $status) {
        $this->title = $title;
        $this->status = $status;
    }

    pub function is_done(): bool {
        return $this->status == TaskStatus::Done;
    }
}

function status_label(TaskStatus $s): string {
    return match ($s) {
        TaskStatus::Todo => "todo",
        TaskStatus::Doing => "doing",
        TaskStatus::Done => "done",
    };
}

function completion_percent(int $done, int $total): int {
    if ($total <= 0) {
        return 0;
    }
    return intval(($done * 100) / $total);
}

$tasks = [
    new Task("Design schema", TaskStatus::Done),
    new Task("Write parser", TaskStatus::Done),
    new Task("Add CLI flags", TaskStatus::Doing),
    new Task("Publish release", TaskStatus::Todo),
];

$doneTasks = array_filter($tasks, fn(Task $task): bool => $task->is_done());
$total = count($tasks);
$done = count($doneTasks);
$pct = completion_percent($done, $total);

$report = [
    "total" => $total,
    "done" => $done,
    "percent" => $pct,
    "next" => status_label($tasks[2]->status),
];
println(json_encode($report));

$t = new Test("tracker");
$t->equal($pct, 50, "half complete");
$t->equal(completion_percent(0, 0), 0, "empty list is 0 percent");
$t->equal(status_label(TaskStatus::Doing), "doing", "doing label");
$t->done();
`,
      expectedOutput: '{"total":4,"done":2,"percent":50,"next":"doing"}',
      sampleOutput: '{"total":4,"done":2,"percent":0,"next":"todo"}\n  FAIL half complete\n       expected 50, got 0\n  ok   empty list is 0 percent\n  FAIL doing label\n       expected "doing", got "todo"\n\ntracker: 1 passed, 2 failed',
      hint: 'Map all three `TaskStatus` cases in `status_label` with `match`, and return `0` when `$total <= 0` in `completion_percent` before computing `intval(($done * 100) / $total)`.'
    },
    quiz: {
      id: 'u06-q4',
      question: 'Why does `completion_percent(int $done, int $total)` check `if ($total <= 0)` before dividing?',
      options: [
        'To avoid dividing by zero when a task list is empty',
        'Because `intval()` rejects positive integers',
        'Because `json_encode()` cannot serialize `100`'
      ],
      answer: 0,
      explanation: 'Guarding `$total <= 0` returns `0` cleanly for empty task lists instead of crashing or producing an invalid value.'
    }
  }
];
