import type { Lesson } from './types';

const UNIT_SUMMARY =
  'Learn how computers manage memory behind the scenes, prevent sneaky data bugs with ownership and borrowing, and build a Safe Bank Vault Ledger.';

export const unit05: Lesson[] = [
  {
    unitSlug: '05-ownership',
    unitNum: 5,
    unitTitle: 'Ownership & Memory Safety',
    unitSummary: UNIT_SUMMARY,
    slug: '01-single-ownership',
    lessonNum: 1,
    title: 'Stack, Heap & Single Ownership',
    summary:
      'Understand where your data actually lives in the computer and how single ownership prevents memory bugs.',
    whyItMatters:
      'Every piece of data takes up real space inside your computer\'s RAM. Knowing **who owns** a piece of data ensures it gets cleaned up exactly once — never forgotten (a *memory leak*) and never deleted twice (a crash).',
    duration: '8 min',
    visualizer: 'ownership-move',
    explanation: [
      {
        heading: 'Two areas of memory: Stack vs Heap',
        paragraphs: [
          'When your program runs, it uses two main spaces in RAM:',
        ],
        bullets: [
          '**Stack** — like a tidy stack of sticky notes for small, short-lived values (like a single number inside a function). Super fast to add and remove.',
          '**Heap** — like a warehouse for bigger objects that may live longer (like a `Locker` or a growing list). Because warehouse space is shared, the program needs clear rules for when to return it.',
        ],
      },
      {
        heading: 'One owner at a time with own',
        paragraphs: [
          'Normal objects in HolyPHP are cleaned up automatically for you. When you want extra-strict safety — like making sure a lock or vault handle can only be held in **one** place at a time — mark its type with `own ClassName`.',
          'If you assign `$backup = $vault;`, ownership **moves** to `$backup`. The old name `$vault` is now empty, so HolyPHP refuses to let you read from `$vault` afterward.',
        ],
        codeExample: {
          caption: 'Moving ownership from $vault to $backup',
          code: `<?php

class Locker {
    public string $label;

    public function __construct(string $label) {
        $this->label = $label;
    }
}

let $vault: own Locker = new Locker("main-vault");
let $backup: own Locker = $vault;

// Only $backup owns the Locker now.
echo "Active owner: " . $backup->label;`,
          output: 'Active owner: main-vault',
        },
        callout: {
          kind: 'why',
          title: 'Why not just let both names point to it?',
          body: 'Think of a real locker key: if two places think they alone are responsible for throwing away the key when they finish, one of them breaks the other\'s lock. Single ownership makes responsibility crystal clear.',
        },
      },
    ],
    exercise: {
      id: 'u05-l01',
      filename: 'move_locker.hphp',
      goal: 'Fix the broken read so the program prints the label from the new owner (`$backup`) instead of the moved variable (`$vault`).',
      starterCode: `<?php

class Locker {
    public string $label;

    public function __construct(string $label) {
        $this->label = $label;
    }
}

let $vault: own Locker = new Locker("vault");
let $backup: own Locker = $vault;

// $vault was moved above — switch this line to the new owner.
echo $vault->label;`,
      solutionCode: `<?php

class Locker {
    public string $label;

    public function __construct(string $label) {
        $this->label = $label;
    }
}

let $vault: own Locker = new Locker("vault");
let $backup: own Locker = $vault;

echo $backup->label;`,
      expectedOutput: 'vault',
      sampleOutput: '',
      hint: 'Ownership transferred into `$backup`, so print `$backup->label`.',
    },
    solutionWalkthrough: [
      '`let $vault: own Locker = new Locker("vault");` creates a uniquely owned `Locker`.',
      '`let $backup: own Locker = $vault;` transfers ownership straight to `$backup` without copying.',
      'Reading `$backup->label` succeeds safely because `$backup` is the sole current owner.',
    ],
    quiz: {
      id: 'u05-q1',
      question: 'After `let $backup: own Locker = $vault;`, which variable owns the `Locker`?',
      options: [
        'Only `$backup` — `$vault` has been moved.',
        'Both `$vault` and `$backup` equally.',
        'Neither — it is deleted immediately.',
      ],
      answer: 0,
      explanation:
        'Single ownership moves responsibility from `$vault` to `$backup`, preventing accidental double-use.',
    },
  },
  {
    unitSlug: '05-ownership',
    unitNum: 5,
    unitTitle: 'Ownership & Memory Safety',
    unitSummary: UNIT_SUMMARY,
    slug: '02-shared-vs-mutable-borrows',
    lessonNum: 2,
    title: 'Borrowing Without Giving Away',
    summary:
      'Let other code peek at a value (or safely edit it) without giving away ownership permanently.',
    whyItMatters:
      'Imagine lending a book to a friend. Many friends can *read* the same book at the same time without conflict. If someone starts *erasing and rewriting pages*, nobody else should be reading it right then. Borrowing turns that common-sense rule into a compiler guarantee.',
    duration: '8 min',
    visualizer: 'borrow-checker',
    explanation: [
      {
        heading: 'Many readers OR one writer',
        paragraphs: [
          'HolyPHP gives you two ways to borrow a value temporarily:',
        ],
        bullets: [
          '**Read-only borrow (`&$score`)** — let as many places read the value as you like (`*$reader` peeks inside).',
          '**Changeable borrow (`&mut $score`)** — give *one* place exclusive permission to change the value (`*$writer = 25;`). Needs `let mut` on the original variable.',
        ],
        codeExample: {
          caption: 'Finish reading before starting a write borrow',
          code: `<?php

let mut $score: int = 10;

// First, borrow just to read.
let $reader = &$score;
echo "Before: " . *$reader;

// $reader is done being used, so now one writer can borrow it.
let $writer = &mut $score;
*$writer = 25;

echo "After: $score";`,
          output: 'Before: 10\nAfter: 25',
        },
        callout: {
          kind: 'tip',
          title: 'A borrow ends right after its last use',
          body: 'You do not need extra curly braces to finish a borrow. The moment HolyPHP sees you never use `$reader` again, it knows the reading borrow is finished and allows `$writer`.',
        },
      },
    ],
    exercise: {
      id: 'u05-l02',
      filename: 'borrow_score.hphp',
      goal: 'Move the `echo "Before: " . *$reader;` line above `let $writer = &mut $score;` so reading finishes before writing begins.',
      starterCode: `<?php

let mut $score: int = 10;

let $reader = &$score;
let $writer = &mut $score;
*$writer = 25;

echo "Before: " . *$reader;
echo "After: $score";`,
      solutionCode: `<?php

let mut $score: int = 10;

let $reader = &$score;
echo "Before: " . *$reader;

let $writer = &mut $score;
*$writer = 25;

echo "After: $score";`,
      expectedOutput: 'Before: 10\nAfter: 25',
      sampleOutput: '',
      hint: 'Print `*$reader` before creating `$writer = &mut $score;`.',
    },
    solutionWalkthrough: [
      'Moving `echo "Before: " . *$reader;` above `$writer` finishes all reads of `$reader` first.',
      'Once `$reader` is no longer needed, `$writer = &mut $score;` has exclusive write access.',
      'Setting `*$writer = 25;` updates `$score` cleanly to `25`.',
    ],
    quiz: {
      id: 'u05-q2',
      question: 'Which combination is allowed at the exact same moment?',
      options: [
        'Three read-only borrows OR one changeable borrow — never both together.',
        'One changeable borrow and two read-only borrows at the same time.',
        'Two changeable borrows writing to the same variable at once.',
      ],
      answer: 0,
      explanation:
        'Preventing simultaneous reading and writing eliminates an entire class of hard-to-spot bugs.',
    },
  },
  {
    unitSlug: '05-ownership',
    unitNum: 5,
    unitTitle: 'Ownership & Memory Safety',
    unitSummary: UNIT_SUMMARY,
    slug: '03-ref-parameters',
    lessonNum: 3,
    title: 'Passing Data Safely to Functions',
    summary:
      'Choose when a function should return a brand-new value and when it should update a caller\'s variable directly.',
    whyItMatters:
      'Normally, changing a parameter inside a function cannot touch the caller\'s variable. Sometimes, though, you *want* a helper like `swap()` or `deposit()` to update the caller\'s box directly.',
    duration: '6 min',
    explanation: [
      {
        heading: 'Updating a caller\'s variable with &$name',
        paragraphs: [
          'Adding `&` before a parameter name — like `int &$balance` — links that parameter directly to the caller\'s variable box. Any change inside the function immediately updates the original variable.',
          'HolyPHP also checks that callers pass a real variable box (not a fixed number like `bump(5);`).',
        ],
        codeExample: {
          caption: 'Swapping two variables using reference parameters',
          code: `<?php

function swap(int &$first, int &$second): void {
    $temp = $first;
    $first = $second;
    $second = $temp;
}

$left = 10;
$right = 99;

swap($left, $right);

echo "Left: $left";
echo "Right: $right";`,
          output: 'Left: 99\nRight: 10',
        },
        callout: {
          kind: 'why',
          title: 'When should I use &$value vs return?',
          body: 'Use `return` whenever a function computes one clean answer (like `area()`). Use `&$value` when updating an existing variable in place is clearer (like `swap()` or `addDeposit()`).',
        },
      },
    ],
    exercise: {
      id: 'u05-l03',
      filename: 'add_bonus.hphp',
      goal: 'Complete `addBonus(int &$score, int $bonus): void` so `$playerScore` becomes `55`.',
      starterCode: `<?php

function addBonus(int &$score, int $bonus): void {
    // Add $bonus directly to $score.
}

$playerScore = 40;
addBonus($playerScore, 15);

echo "Score: $playerScore";`,
      solutionCode: `<?php

function addBonus(int &$score, int $bonus): void {
    $score = $score + $bonus;
}

$playerScore = 40;
addBonus($playerScore, 15);

echo "Score: $playerScore";`,
      expectedOutput: 'Score: 55',
      sampleOutput: 'Score: 40',
      hint: 'Inside `addBonus`, write `$score = $score + $bonus;`.',
    },
    solutionWalkthrough: [
      '`int &$score` connects directly to the caller\'s `$playerScore` box.',
      'Adding `$bonus` updates `$playerScore` in place from `40` to `55`.',
      'At the call site, you just write `addBonus($playerScore, 15);` with no extra symbols.',
    ],
    quiz: {
      id: 'u05-q3',
      question: 'Why does `addBonus(40, 15);` fail to compile when `$score` is `int &$score`?',
      options: [
        'Because `40` is a fixed number, not a variable box that can be modified.',
        'Because `40` is too large for an `int`.',
        'Because functions cannot take two numbers.',
      ],
      answer: 0,
      explanation:
        'A reference parameter needs a real variable box so it has somewhere valid to save the updated value.',
    },
  },
  {
    unitSlug: '05-ownership',
    unitNum: 5,
    unitTitle: 'Ownership & Memory Safety',
    unitSummary: UNIT_SUMMARY,
    slug: '04-memory-safety-lab',
    lessonNum: 4,
    title: 'Mini-App: Safe Bank Vault Ledger',
    summary:
      'Build a tiny bank ledger combining uniquely owned vaults (`own`), safe reference updates, and clear balance checks.',
    whyItMatters:
      'Financial software cannot afford duplicate ownership or accidental overdrafts. Putting ownership, references, and validation together gives you a small blueprint for safe, trustworthy programs.',
    duration: '10 min',
    isMiniApp: true,
    explanation: [
      {
        heading: 'How our ledger stays safe',
        paragraphs: [
          'We model a `Vault` whose label and balance are stored inside one uniquely owned object (`own Vault`), and we use a small reference helper `applyDeposit(int &$balance, int $amount)` to update balances safely.',
        ],
        codeExample: {
          caption: 'A uniquely owned Vault object',
          code: `<?php

class Vault {
    public string $owner;
    public int $balance;

    public function __construct(string $owner, int $balance) {
        $this->owner = $owner;
        $this->balance = $balance;
    }
}

let $vault: own Vault = new Vault("Noah", 100);
echo $vault->owner . ": " . $vault->balance;`,
          output: 'Noah: 100',
        },
      },
    ],
    miniAppSteps: [
      'Complete `deposit(int &$balance, int $amount): void` so it rejects amounts `<= 0` and adds positive amounts to `$balance`.',
      'Complete `withdraw(int &$balance, int $amount): bool` so it returns `false` if `$amount > $balance` or `<= 0`, otherwise subtracts and returns `true`.',
      'Move ownership of the `Vault` from `$primaryVault` to `$auditVault` using `let $auditVault: own Vault = $primaryVault;`.',
      'Print the final balance from `$auditVault`: `Final balance for Noah: 130`.',
    ],
    exercise: {
      id: 'u05-l04',
      filename: 'vault_ledger.hphp',
      goal: 'Finish `deposit()` and `withdraw()` and print `Final balance for Noah: 130` from `$auditVault`.',
      starterCode: `<?php

class Vault {
    public string $owner;
    public int $balance;

    public function __construct(string $owner, int $balance) {
        $this->owner = $owner;
        $this->balance = $balance;
    }
}

function deposit(int &$balance, int $amount): void {
    if ($amount <= 0) {
        return;
    }

    // Add $amount to $balance.
}

function withdraw(int &$balance, int $amount): bool {
    if ($amount <= 0 || $amount > $balance) {
        return false;
    }

    // Subtract $amount from $balance and return true.
    return false;
}

let $primaryVault: own Vault = new Vault("Noah", 100);
let mut $workingBalance: int = $primaryVault->balance;

deposit($workingBalance, 50);
$ok = withdraw($workingBalance, 20);
$blocked = withdraw($workingBalance, 500);

echo "Withdraw 20 ok: " . ($ok ? "yes" : "no");
echo "Withdraw 500 ok: " . ($blocked ? "yes" : "no");

let $auditVault: own Vault = $primaryVault;
echo "Final balance for " . $auditVault->owner . ": " . $workingBalance;`,
      solutionCode: `<?php

class Vault {
    public string $owner;
    public int $balance;

    public function __construct(string $owner, int $balance) {
        $this->owner = $owner;
        $this->balance = $balance;
    }
}

function deposit(int &$balance, int $amount): void {
    if ($amount <= 0) {
        return;
    }

    $balance = $balance + $amount;
}

function withdraw(int &$balance, int $amount): bool {
    if ($amount <= 0 || $amount > $balance) {
        return false;
    }

    $balance = $balance - $amount;
    return true;
}

let $primaryVault: own Vault = new Vault("Noah", 100);
let mut $workingBalance: int = $primaryVault->balance;

deposit($workingBalance, 50);
$ok = withdraw($workingBalance, 20);
$blocked = withdraw($workingBalance, 500);

echo "Withdraw 20 ok: " . ($ok ? "yes" : "no");
echo "Withdraw 500 ok: " . ($blocked ? "yes" : "no");

let $auditVault: own Vault = $primaryVault;
echo "Final balance for " . $auditVault->owner . ": " . $workingBalance;`,
      expectedOutput: 'Withdraw 20 ok: yes\nWithdraw 500 ok: no\nFinal balance for Noah: 130',
      sampleOutput: 'Withdraw 20 ok: no\nWithdraw 500 ok: no\nFinal balance for Noah: 100',
      hint: 'Write `$balance = $balance + $amount;` in `deposit()`, and `$balance = $balance - $amount; return true;` in `withdraw()`.',
    },
    solutionWalkthrough: [
      '`deposit()` updates `$workingBalance` directly via `&$balance`, turning `100` into `150`.',
      '`withdraw()` returns a `bool` so the caller knows immediately whether `20` succeeded (`yes`) and `500` was safely refused (`no`).',
      'Transferring ownership to `$auditVault` guarantees only one variable holds the `Vault` at the end.',
    ],
    quiz: {
      id: 'u05-q4',
      question: 'Why does `withdraw(500)` leave `$workingBalance` at `130` instead of `-370`?',
      options: [
        'It checks `$amount > $balance` first and returns `false` before subtracting.',
        'Because `int` cannot store negative numbers.',
        'Because `echo` hides negative numbers.',
      ],
      answer: 0,
      explanation:
        'Guarding the withdrawal condition first prevents overdrafts while cleanly informing the caller.',
    },
  },
];
