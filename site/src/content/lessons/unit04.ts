import type { Lesson } from './types';

export const unit04: Lesson[] = [
  {
    unitSlug: '04-ownership',
    unitNum: 4,
    unitTitle: 'Ownership & Borrowing',
    unitSummary:
      'Prevent use-after-move bugs, aliasing conflicts, and reference cycles at compile time with single ownership, borrows, and weak references.',
    slug: '01-single-ownership',
    lessonNum: 1,
    title: 'Single Ownership',
    summary:
      'Mark a handle with own ClassName to enforce exactly one live owner at a time, turning use-after-move bugs into compile-time errors.',
    duration: '9 min',
    visualizer: 'ownership-move',
    explanation: [
      {
        heading: 'One owner at a time',
        paragraphs: [
          'Ordinary objects in HolyPHP are already reference-counted automatically. When you want stricter single-owner guarantees, type a binding or return type as own ClassName — written without angle brackets.',
          'Assigning an owned binding to another variable moves ownership instead of copying it. After the move, the original variable is no longer valid to read.',
        ],
        bullets: [
          'Declare an owned binding with let $vault: own Locker = new Locker("vault");.',
          'Assigning let $backup = $vault; transfers ownership to $backup.',
          'Reading $vault->label after the move fails at compile time: use of $vault->label while overlapping place $vault is moved.',
        ],
        codeNote:
          'HolyPHP 2.4.0 uses own ClassName directly (no angle brackets like own<Locker>). You can also return an owned value from a factory function with : own Locker.',
      },
      {
        heading: 'Restoring ownership by reassignment',
        paragraphs: [
          'Moving out of a binding invalidates only the old value inside it, not the variable name itself. If the variable was declared with let mut, assigning a fresh Locker restores ownership immediately.',
          'Use owned bindings for resources whose lifecycle should stay unambiguous, such as locks, buffers, or uniquely owned state records.',
        ],
        bullets: [
          'let mut $a: own Locker = new Locker("first"); allows re-initializing $a after a move.',
          'After let $b = $a; and $a = new Locker("second");, both $b and $a own distinct objects.',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
let $vault: own Locker = new Locker("vault");
let $backup: own Locker = $vault;
// $vault is moved here — reading $vault->label fails to compile
echo $backup->label . "\\n";`,
      python: `vault = Locker("vault")
backup = vault
# Both names still alias the same object at runtime
print(vault.label, backup.label)`,
      php: `<?php
$vault = new Locker("vault");
$backup = $vault;
// Both variables point to the same object handle
echo $vault->label . " " . $backup->label . "\\n";`,
      note: 'In Python and PHP, assigning an object creates another alias to the same instance. HolyPHP’s own ClassName enforces a single live owner and rejects reads through the moved binding at compile time.',
    },
    exercise: {
      id: 'u04-l01',
      filename: 'move_locker.hphp',
      goal: 'Fix the use-after-move compile error by reading label from the new owner ($backup) instead of the moved binding ($vault).',
      starterCode: `<?php
class Locker {
    public string $label;
    public function __construct(string $label) {
        $this->label = $label;
    }
}

let $vault: own Locker = new Locker("vault");
let $backup: own Locker = $vault;
echo $vault->label . "\\n";`,
      solutionCode: `<?php
class Locker {
    public string $label;
    public function __construct(string $label) {
        $this->label = $label;
    }
}

let $vault: own Locker = new Locker("vault");
let $backup: own Locker = $vault;
echo $backup->label . "\\n";`,
      expectedOutput: 'vault',
      sampleOutput: '',
      hint: 'Ownership moved into $backup, so print $backup->label instead of $vault->label.',
    },
    quiz: {
      id: 'u04-q1',
      question: 'Which syntax declares an owned Locker binding in HolyPHP 2.4.0?',
      options: [
        'let $vault: own Locker = new Locker("vault");',
        'let $vault: own<Locker> = new Locker("vault");',
        'let own $vault = move Locker("vault");',
      ],
      answer: 0,
      explanation: 'HolyPHP spells owned types as own ClassName without angle brackets.',
    },
  },
  {
    unitSlug: '04-ownership',
    unitNum: 4,
    unitTitle: 'Ownership & Borrowing',
    unitSummary:
      'Prevent use-after-move bugs, aliasing conflicts, and reference cycles at compile time with single ownership, borrows, and weak references.',
    slug: '02-shared-vs-mutable-borrows',
    lessonNum: 2,
    title: 'Shared vs Mutable Borrows',
    summary:
      'Borrow values temporarily with &$x (many readers) or &mut $x (one writer), and see how non-lexical lifetimes end borrows at their last use.',
    duration: '10 min',
    visualizer: 'borrow-checker',
    explanation: [
      {
        heading: 'Many readers or one writer',
        paragraphs: [
          'Borrowing lets you access a value without moving ownership. A shared borrow (&$x) allows multiple simultaneous readers; an exclusive mutable borrow (&mut $x) grants write access to a single borrower.',
          'The compiler forbids taking &mut $x while a shared borrow of $x is still live, and forbids mutating $x directly while any borrow still has a later use.',
        ],
        bullets: [
          'Create a shared borrow with let $r = &$x; and read through it with *$r.',
          'Create a mutable borrow of a let mut variable with let $m = &mut $x;.',
          'Write through a mutable borrow explicitly with *$m = *$m + 5; or *$m = 25;.',
        ],
        codeNote:
          'In HolyPHP 2.4.0, write *$m = *$m + 5; rather than compound *$m += 5; when updating through a dereferenced mutable borrow.',
      },
      {
        heading: 'Non-lexical lifetimes (NLL)',
        paragraphs: [
          'A borrow does not stay alive until the closing brace } of its block. It ends right after its last use.',
          'If you finish reading *$r before taking let $m = &mut $score;, the compiler sees that the shared borrow is already done and accepts the mutable borrow cleanly.',
        ],
        bullets: [
          'Error: taking $m = &mut $score while $r is still read below.',
          'Valid: finish all reads of *$r first, then take $m = &mut $score and mutate.',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
let mut $score: int = 10;
let $r = &$score;
echo "before: " . *$r . "\\n";
// $r is no longer used, so its shared borrow ends here
let $m = &mut $score;
*$m = 25;
echo "after: " . $score . "\\n";`,
      python: `score = 10
r = score
print(f"before: {r}")
score = 25
print(f"after: {score}")`,
      php: `<?php
$score = 10;
$r = &$score;
echo "before: " . $r . "\\n";
$score = 25; // Silently changes what $r sees too`,
      note: 'PHP references alias freely and let writes surprise readers. HolyPHP checks shared vs mutable borrows at compile time and releases each borrow after its last use.',
    },
    exercise: {
      id: 'u04-l02',
      filename: 'borrow_score.hphp',
      goal: 'Fix the conflicting borrow error by finishing the read of *$r before creating the mutable borrow $m, then print "before: 10" and "after: 25".',
      starterCode: `<?php
let mut $score: int = 10;
let $r = &$score;
let $m = &mut $score;
*$m = 25;
echo "before: " . *$r . "\\n";
echo "after: " . $score . "\\n";`,
      solutionCode: `<?php
let mut $score: int = 10;
let $r = &$score;
echo "before: " . *$r . "\\n";
let $m = &mut $score;
*$m = 25;
echo "after: " . $score . "\\n";`,
      expectedOutput: 'after: 25',
      sampleOutput: '',
      hint: 'Move echo "before: " . *$r . "\\n"; right above let $m = &mut $score; so $r ends before $m starts.',
    },
    quiz: {
      id: 'u04-q2',
      question: 'When does a shared borrow let $r = &$score end under non-lexical lifetimes?',
      options: [
        'Immediately after the last use of $r',
        'Only when the program exits',
        'At the line where let $m = &mut $score is declared, even if $r is used later',
      ],
      answer: 0,
      explanation: 'Borrows remain active only until their last use, so placing all reads of *$r before a mutable borrow resolves the conflict.',
    },
  },
  {
    unitSlug: '04-ownership',
    unitNum: 4,
    unitTitle: 'Ownership & Borrowing',
    unitSummary:
      'Prevent use-after-move bugs, aliasing conflicts, and reference cycles at compile time with single ownership, borrows, and weak references.',
    slug: '03-ref-parameters',
    lessonNum: 3,
    title: 'By-Reference Parameters',
    summary:
      'Let a function mutate a caller’s variable in place with PHP-style Type &$x parameters, while the compiler ensures callers pass real variables.',
    duration: '8 min',
    explanation: [
      {
        heading: 'Mutating caller variables with &$x',
        paragraphs: [
          'In HolyPHP, plain scalar parameters are immutable by default — assigning to them directly is a compile-time error. Putting & before the parameter name (int &$n) marks it as a mutable reference bound directly to the caller’s variable.',
          'The call site stays clean — you write bump($count, 3); without an extra &.',
        ],
        bullets: [
          'Declare a mutable reference parameter as Type &$name (for example, int &$a, int &$b).',
          'Changes made inside the function update the caller’s variable immediately.',
          'Passing a non-variable like bump(5) is rejected at compile time: a by-reference argument must be a variable.',
        ],
      },
      {
        heading: 'Choosing between return values and &$x',
        paragraphs: [
          'Prefer returning a new value when a function computes a single result — it composes more easily in expressions and tests. Reach for &$x when a helper naturally updates existing state in place, such as swap() or appending to an accumulator.',
        ],
        bullets: [
          'Good fit for &$x: swap(int &$a, int &$b), normalize(string &$s), increment counters.',
          'Good fit for return values: pure math, formatting helpers, and lookup functions.',
        ],
        codeNote:
          'You can combine default values with reference parameters: function bump(int &$n, int $by = 1): void.',
      },
    ],
    comparisons: {
      holyphp: `<?php
function swap(int &$a, int &$b): void {
    $tmp = $a;
    $a = $b;
    $b = $tmp;
}

$x = 1;
$y = 9;
swap($x, $y);
echo "$x $y\\n";`,
      python: `x, y = 1, 9
# Python cannot rebind caller scalar variables via parameters; return a tuple
def swap(a: int, b: int) -> tuple[int, int]:
    return b, a

x, y = swap(x, y)`,
      php: `<?php
function swap(int &$a, int &$b): void {
    $tmp = $a;
    $a = $b;
    $b = $tmp;
}`,
      note: 'HolyPHP preserves PHP’s Type &$x parameter syntax for in-place updates and enforces at compile time that callers pass a real variable rather than a literal or expression.',
    },
    exercise: {
      id: 'u04-l03',
      filename: 'swap_values.hphp',
      goal: 'Add & to both parameters of swap() so calling swap($x, $y) swaps the caller’s variables and prints "9 1".',
      starterCode: `<?php
function swap(int $a, int $b): void {
    $tmp = $a;
    $a = $b;
    $b = $tmp;
}

$x = 1;
$y = 9;
swap($x, $y);
echo "$x $y\\n";`,
      solutionCode: `<?php
function swap(int &$a, int &$b): void {
    $tmp = $a;
    $a = $b;
    $b = $tmp;
}

$x = 1;
$y = 9;
swap($x, $y);
echo "$x $y\\n";`,
      expectedOutput: '9 1',
      sampleOutput: '',
      hint: 'Change function swap(int $a, int $b): void to function swap(int &$a, int &$b): void.',
    },
    quiz: {
      id: 'u04-q3',
      question: 'What happens when you call bump(5) on function bump(int &$n): void?',
      options: [
        'Compilation fails because a by-reference argument must be a variable',
        'It mutates a hidden constant inside the binary',
        'It silently converts the call to pass-by-value',
      ],
      answer: 0,
      explanation: 'A mutable reference parameter needs a real variable slot to update, so the compiler rejects literals and temporary expressions.',
    },
  },
  {
    unitSlug: '04-ownership',
    unitNum: 4,
    unitTitle: 'Ownership & Borrowing',
    unitSummary:
      'Prevent use-after-move bugs, aliasing conflicts, and reference cycles at compile time with single ownership, borrows, and weak references.',
    slug: '04-memory-safety-lab',
    lessonNum: 4,
    title: 'Weak Refs & Safety Lab',
    summary:
      'Break object reference cycles with pub weak Node $owner; and opt a module into strict compile-time enforcement with declare(enforce_memory_safety=1);.',
    duration: '10 min',
    explanation: [
      {
        heading: 'Breaking cycles with weak properties',
        paragraphs: [
          'When a child node holds a strong reference back to its owner node, neither object’s reference count drops to zero naturally. Marking the back-pointer with weak creates a non-owning link that turns into null automatically when the target is no longer strongly held.',
          'Declare a weak property as pub weak Node $owner;. Avoid naming a property parent because parent is reserved after ->.',
        ],
        bullets: [
          'Reading a weak property produces a nullable ?Node.',
          'Guard the resolved reference with if ($up !== null) before reading fields like $up->name.',
          'After the last strong reference disappears, checking $child->owner == null confirms the link was cleared.',
        ],
        codeNote:
          'Copy $child->owner into a local variable ($up = $child->owner;) before checking null so the target stays alive while you inspect it.',
      },
      {
        heading: 'Opting into strict memory safety',
        paragraphs: [
          'Add declare(enforce_memory_safety=1); at the top of a file to guarantee the module compiles under strict memory-safety rules, rejecting unsafe blocks and unsafe builtins.',
          'Combine declare(enforce_memory_safety=1); with own ClassName, borrows, and weak properties to keep ownership and lifetime contracts explicit across an entire file.',
        ],
        bullets: [
          'Place declare(enforce_memory_safety=1); as the first statement after <?php.',
          'Use weak properties for caches, observers, and upward tree links.',
        ],
      },
    ],
    comparisons: {
      holyphp: `<?php
declare(enforce_memory_safety=1);

class Node {
    pub string $name = "";
    pub weak Node $owner;
}`,
      python: `import weakref

class Node:
    def __init__(self, name: str):
        self.name = name
        self._owner = None
    def set_owner(self, owner):
        self._owner = weakref.ref(owner)`,
      php: `<?php
class Node {
    public string $name = "";
    public ?WeakReference $owner = null;
}`,
      note: 'HolyPHP builds weak references directly into property syntax (pub weak Node $owner;) and returns a checked ?Node on read, without wrapper calls.',
    },
    exercise: {
      id: 'u04-l04',
      filename: 'safety_lab.hphp',
      goal: 'Fix the compile error by checking $up !== null before reading $up->name, then drop the strong reference and print "owner cleared" when $child->owner == null.',
      starterCode: `<?php
declare(enforce_memory_safety=1);

class Node {
    pub string $name = "";
    pub weak Node $owner;
}

$root = new Node();
$root->name = "root";
$child = new Node();
$child->owner = $root;

$up = $child->owner;
echo "owner: " . $up->name . "\\n";`,
      solutionCode: `<?php
declare(enforce_memory_safety=1);

class Node {
    pub string $name = "";
    pub weak Node $owner;
}

$root = new Node();
$root->name = "root";
$child = new Node();
$child->owner = $root;

$up = $child->owner;
if ($up !== null) {
    echo "owner: " . $up->name . "\\n";
}
$up = null;
$root = new Node();
if ($child->owner == null) {
    echo "owner cleared\\n";
}`,
      expectedOutput: 'owner cleared',
      sampleOutput: '',
      hint: 'Wrap echo "owner: " . $up->name . "\\n"; in if ($up !== null) { ... }, then clear $up = null; and reassign $root = new Node(); before checking if ($child->owner == null).',
    },
    quiz: {
      id: 'u04-q4',
      question: 'What happens to a pub weak Node $owner; property after the last strong reference to its target is gone?',
      options: [
        'It resolves to null instead of keeping the object alive',
        'It becomes a strong reference automatically',
        'It throws an exception when declared',
      ],
      answer: 0,
      explanation: 'A weak reference does not keep its target alive; once no strong reference remains, reading it evaluates to null.',
    },
  },
];
