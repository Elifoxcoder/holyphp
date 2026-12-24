import type { Lesson } from './types';

const UNIT_SUMMARY =
  'Work with text, group data in lists and labeled maps, design your own types with classes, handle errors safely, and build a Store Inventory app.';

export const unit04: Lesson[] = [
  {
    unitSlug: '04-data-structures',
    unitNum: 4,
    unitTitle: 'Lists, Maps & Blueprints',
    unitSummary: UNIT_SUMMARY,
    slug: '01-strings-and-text',
    lessonNum: 1,
    title: 'Working with Text (Strings)',
    summary:
      'Clean up messy user input, measure lengths, search for words, and replace parts of a message.',
    whyItMatters:
      'Real users type extra spaces, mix uppercase and lowercase letters, or leave words misspelled. Almost every app cleans and inspects text before saving or displaying it.',
    duration: '6 min',
    explanation: [
      {
        heading: 'How computers store text',
        paragraphs: [
          'A **string** is simply a row of characters stored side by side in memory — letters, digits, spaces, and punctuation.',
          'HolyPHP gives you built-in tools to clean and inspect any string without changing the original unless you save the result back into a variable.',
        ],
        codeExample: {
          caption: 'Cleaning messy input step by step',
          code: `<?php

$rawInput = "   Hello World   ";

$cleaned = trim($rawInput);
$shouted = strtoupper($cleaned);
$length = strlen($cleaned);

echo "Cleaned: [$cleaned]";
echo "Shouted: $shouted";
echo "Length: $length";`,
          output: 'Cleaned: [Hello World]\nShouted: HELLO WORLD\nLength: 11',
        },
        callout: {
          kind: 'tip',
          title: 'Always save the returned string',
          body: 'Tools like `trim($text)` and `str_replace(...)` hand back a *new* piece of text. If you forget to store it with `$cleaned = trim($rawInput);`, the cleaned version disappears immediately.',
        },
      },
      {
        heading: 'Searching and replacing words',
        paragraphs: [
          'You can ask whether a sentence contains a word using `str_contains()`, which returns a `bool` (`true` or `false`). To swap one word for another, use `str_replace()`.',
        ],
        codeExample: {
          caption: 'Checking for a keyword and replacing text',
          code: `<?php

$email = "  Maya@Example.COM ";

$normalized = strtolower(trim($email));
$hasAtSign = str_contains($normalized, "@");
$updated = str_replace("example.com", "holyphp.local", $normalized);

echo "Normalized: $normalized";
echo "Looks valid: " . ($hasAtSign ? "yes" : "no");
echo "Updated: $updated";`,
          output: 'Normalized: maya@example.com\nLooks valid: yes\nUpdated: maya@holyphp.local',
        },
      },
    ],
    exercise: {
      id: 'u04-l01',
      filename: 'clean_username.hphp',
      goal: 'Trim spaces around `$rawUsername`, convert it to lowercase, replace spaces inside it with `"_"`, and print `Username: anna_smith`.',
      starterCode: `<?php

$rawUsername = "  Anna Smith  ";

$username = $rawUsername;

echo "Username: $username";`,
      solutionCode: `<?php

$rawUsername = "  Anna Smith  ";

// Clean outer spaces, make lowercase, then swap inner space for "_".
$trimmed = trim($rawUsername);
$lower = strtolower($trimmed);
$username = str_replace(" ", "_", $lower);

echo "Username: $username";`,
      expectedOutput: 'Username: anna_smith',
      sampleOutput: 'Username:   Anna Smith  ',
      hint: 'Run `trim()`, then `strtolower()`, then `str_replace(" ", "_", ...)` step by step.',
    },
    solutionWalkthrough: [
      '`trim($rawUsername)` removes the extra spaces at the start and end.',
      '`strtolower($trimmed)` makes every letter lowercase so `"Anna"` and `"anna"` match consistently.',
      '`str_replace(" ", "_", $lower)` turns the remaining space between the names into an underscore.',
    ],
    quiz: {
      id: 'u04-q1',
      question: 'What happens if you write `trim($name);` without storing its result?',
      options: [
        'The trimmed version is thrown away and `$name` stays unchanged.',
        '`$name` is deleted from memory.',
        'It prints `$name` automatically.',
      ],
      answer: 0,
      explanation:
        'String helpers return a fresh string instead of mutating the original box, so assign the result to a variable.',
    },
  },
  {
    unitSlug: '04-data-structures',
    unitNum: 4,
    unitTitle: 'Lists, Maps & Blueprints',
    unitSummary: UNIT_SUMMARY,
    slug: '02-lists-and-maps',
    lessonNum: 2,
    title: 'Lists & Key-Value Maps',
    summary:
      'Store many related values in one organized collection instead of juggling dozens of separate variables.',
    whyItMatters:
      'Imagine tracking a shopping cart with `$item1`, `$item2`, `$item3`… what if someone buys 50 things? **Lists** hold items in order, and **maps** attach meaningful labels to each piece of data.',
    duration: '7 min',
    explanation: [
      {
        heading: 'Ordered lists',
        paragraphs: [
          'A **list** groups multiple values inside square brackets `[...]`. Computers start counting positions from **`0`** (called the *index*), so the first item is at position `0`, the second at `1`, and so on.',
        ],
        codeExample: {
          caption: 'Creating a list, adding an item, and looping through it',
          code: `<?php

$groceries = ["Apples", "Bread", "Milk"];

array_push($groceries, "Cheese");

$itemCount = count($groceries);
echo "Items in list: $itemCount";
echo "First item: " . $groceries[0];

foreach ($groceries as $item) {
    echo "- $item";
}`,
          output: 'Items in list: 4\nFirst item: Apples\n- Apples\n- Bread\n- Milk\n- Cheese',
        },
        callout: {
          kind: 'why',
          title: 'Why do computers start counting at 0?',
          body: 'An index means "how many steps from the start." The very first item is 0 steps away from the beginning, the second item is 1 step away, and the third is 2 steps away.',
        },
      },
      {
        heading: 'Key-value maps',
        paragraphs: [
          'When positions like `0` and `1` are hard to remember, use a **map**. A map pairs a clear label (the *key*) with a value using `=>`. Think of a contact card: `"name"` points to `"Lukas"`, and `"city"` points to `"Bern"`.',
        ],
        codeExample: {
          caption: 'Reading labeled fields from a map',
          code: `<?php

$contact = [
    "name" => "Lukas",
    "city" => "Bern",
];

echo "Name: " . $contact["name"];
echo "City: " . $contact["city"];`,
          output: 'Name: Lukas\nCity: Bern',
        },
      },
    ],
    exercise: {
      id: 'u04-l02',
      filename: 'shopping_list.hphp',
      goal: 'Add `"Tea"` to `$items` with `array_push`, loop through `$items` with `foreach`, and print the count as `Total items: 4`.',
      starterCode: `<?php

$items = ["Coffee", "Sugar", "Oats"];

// Add "Tea" here.

foreach ($items as $item) {
    echo "- $item";
}

echo "Total items: " . count($items);`,
      solutionCode: `<?php

$items = ["Coffee", "Sugar", "Oats"];

array_push($items, "Tea");

foreach ($items as $item) {
    echo "- $item";
}

echo "Total items: " . count($items);`,
      expectedOutput: '- Coffee\n- Sugar\n- Oats\n- Tea\nTotal items: 4',
      sampleOutput: '- Coffee\n- Sugar\n- Oats\nTotal items: 3',
      hint: 'Call `array_push($items, "Tea");` before the `foreach` loop.',
    },
    solutionWalkthrough: [
      '`array_push($items, "Tea");` appends `"Tea"` to the end of the list.',
      '`foreach ($items as $item)` visits each item cleanly without needing manual index numbers.',
      '`count($items)` counts how many items are inside the list (`4`).',
    ],
    quiz: {
      id: 'u04-q2',
      question: 'In `$colors = ["red", "green", "blue"];`, what is `$colors[1]`?',
      options: [
        '"green" (because counting starts at 0)',
        '"red"',
        '"blue"',
      ],
      answer: 0,
      explanation:
        'Position `0` is `"red"`, position `1` is `"green"`, and position `2` is `"blue"`.',
    },
  },
  {
    unitSlug: '04-data-structures',
    unitNum: 4,
    unitTitle: 'Lists, Maps & Blueprints',
    unitSummary: UNIT_SUMMARY,
    slug: '03-classes-and-interfaces',
    lessonNum: 3,
    title: 'Creating Your Own Types (Classes & Interfaces)',
    summary:
      'Design custom blueprints that bundle related data and actions together into one tidy object.',
    whyItMatters:
      'Real things — like a bank account, a book, or a user — have several pieces of data *and* actions that belong to them. A **class** lets you describe that blueprint once and create as many real copies as you need.',
    duration: '8 min',
    explanation: [
      {
        heading: 'A class is a blueprint; new builds a copy',
        paragraphs: [
          'Think of a cookie cutter (`class`) versus the actual cookies (`new`). Inside a class, **properties** store the data (like `$title`), and **methods** are functions that belong to that blueprint.',
          'The special method `__construct(...)` runs automatically when you build a new copy with `new`. Inside a method, `$this` means "this specific copy."',
        ],
        codeExample: {
          caption: 'A Book blueprint with data and a helper method',
          code: `<?php

class Book {
    public string $title;
    public int $pages;

    public function __construct(string $title, int $pages) {
        $this->title = $title;
        $this->pages = $pages;
    }

    public function summary(): string {
        return $this->title . " (" . $this->pages . " pages)";
    }
}

$book = new Book("Star Map", 180);
echo $book->summary();`,
          output: 'Star Map (180 pages)',
        },
        callout: {
          kind: 'why',
          title: 'Why use private properties?',
          body: 'Marking a property `private` keeps outside code from accidentally setting an impossible value (like `-50` pages). Outside code goes through your methods instead, where you can enforce sensible rules.',
        },
      },
      {
        heading: 'Shared promises with interface',
        paragraphs: [
          'An **interface** describes *what* methods a class must provide without dictating *how* it implements them. Any class that writes `implements Labelable` promises to offer those exact methods.',
        ],
        codeExample: {
          caption: 'Two classes honoring the same contract',
          code: `<?php

interface Labelable {
    public function label(): string;
}

class Tag implements Labelable {
    private string $name;

    public function __construct(string $name) {
        $this->name = $name;
    }

    public function label(): string {
        return "#" . $this->name;
    }
}

$tag = new Tag("urgent");
echo $tag->label();`,
          output: '#urgent',
        },
      },
    ],
    exercise: {
      id: 'u04-l03',
      filename: 'counter_class.hphp',
      goal: 'Finish `increment()` so it increases `$this->count` by `1`, then call it twice and print `Count: 2`.',
      starterCode: `<?php

class Counter {
    private int $count;

    public function __construct() {
        $this->count = 0;
    }

    public function increment(): void {
        // Increase $this->count by 1.
    }

    public function value(): int {
        return $this->count;
    }
}

$counter = new Counter();
$counter->increment();
$counter->increment();

echo "Count: " . $counter->value();`,
      solutionCode: `<?php

class Counter {
    private int $count;

    public function __construct() {
        $this->count = 0;
    }

    public function increment(): void {
        $this->count = $this->count + 1;
    }

    public function value(): int {
        return $this->count;
    }
}

$counter = new Counter();
$counter->increment();
$counter->increment();

echo "Count: " . $counter->value();`,
      expectedOutput: 'Count: 2',
      sampleOutput: 'Count: 0',
      hint: 'Write `$this->count = $this->count + 1;` inside `increment()`.',
    },
    solutionWalkthrough: [
      '`private int $count;` hides the raw counter so nothing outside can corrupt it.',
      '`__construct()` starts every new `Counter` cleanly at `0`.',
      'Each call to `increment()` updates `$this->count` by `1`, and `value()` hands back the current total.',
    ],
    quiz: {
      id: 'u04-q3',
      question: 'What is the difference between a `class` and `new Book(...)`?',
      options: [
        'The `class` is the blueprint; `new Book(...)` builds a real usable object from that blueprint.',
        'They are two completely unrelated files.',
        '`new` deletes the class after running once.',
      ],
      answer: 0,
      explanation:
        'You define a `class` once, and you can build many independent objects from it with `new`.',
    },
  },
  {
    unitSlug: '04-data-structures',
    unitNum: 4,
    unitTitle: 'Lists, Maps & Blueprints',
    unitSummary: UNIT_SUMMARY,
    slug: '04-inventory-mini-app',
    lessonNum: 4,
    title: 'Mini-App: Store Inventory & Order Checker',
    summary:
      'Combine enums, classes, and safe error handling (`try` / `catch`) to process store orders without crashing.',
    whyItMatters:
      'Things go wrong in the real world — a customer asks for 10 items when only 3 are in stock. Combining fixed states (`enum`) with graceful error handling (`try` / `catch`) lets your app explain the problem calmly instead of crashing.',
    duration: '10 min',
    isMiniApp: true,
    explanation: [
      {
        heading: 'Fixed choices with enum',
        paragraphs: [
          'If a status can only ever be `InStock`, `LowStock`, or `SoldOut`, using plain strings invites typos like `"in_stok"`. An **enum** restricts a value to an exact list of approved names.',
        ],
        codeExample: {
          caption: 'Translating an enum value cleanly with match',
          code: `<?php

enum StockStatus {
    InStock;
    LowStock;
    SoldOut;
}

function statusLabel(StockStatus $status): string {
    return match ($status) {
        StockStatus::InStock => "Available",
        StockStatus::LowStock => "Almost gone",
        StockStatus::SoldOut => "Sold out",
    };
}

echo statusLabel(StockStatus::LowStock);`,
          output: 'Almost gone',
        },
      },
      {
        heading: 'Handling mistakes safely with try and catch',
        paragraphs: [
          'When an order asks for more items than exist in stock, `throw "Not enough stock";` stops the unsafe action immediately. Wrapping the call in `try { ... } catch (mixed $error) { ... }` lets you catch that message and show a friendly reply.',
        ],
        callout: {
          kind: 'watch-out',
          title: 'Use one catch block per try',
          body: 'In HolyPHP, each `try` pairs with a single `catch (mixed $error)` block. Keep your error handling simple and clear inside that block.',
        },
      },
    ],
    miniAppSteps: [
      'Define the `StockStatus` enum (`InStock`, `LowStock`, `SoldOut`).',
      'Inside `Product::sell(int $quantity)`, check if `$quantity <= 0` or `$quantity > $this->stock` and `throw` a clear message if so.',
      'Subtract `$quantity` from `$this->stock` when the order is valid.',
      'Wrap two orders inside `try / catch`: a valid order of `3` mugs and an invalid order of `10` mugs.',
    ],
    exercise: {
      id: 'u04-l04',
      filename: 'store_inventory.hphp',
      goal: 'Complete `sell()` so selling `3` mugs leaves `2` in stock (`LowStock`), and selling `10` mugs is caught cleanly with `Order failed: Not enough stock`.',
      starterCode: `<?php

enum StockStatus {
    InStock;
    LowStock;
    SoldOut;
}

class Product {
    public string $name;
    public int $stock;

    public function __construct(string $name, int $stock) {
        $this->name = $name;
        $this->stock = $stock;
    }

    public function sell(int $quantity): void {
        if ($quantity <= 0) {
            throw "Quantity must be positive";
        }

        // Throw "Not enough stock" if $quantity is bigger than $this->stock.

        $this->stock = $this->stock - $quantity;
    }

    public function status(): StockStatus {
        if ($this->stock == 0) {
            return StockStatus::SoldOut;
        }
        if ($this->stock <= 2) {
            return StockStatus::LowStock;
        }
        return StockStatus::InStock;
    }
}

$mug = new Product("Ceramic Mug", 5);

try {
    $mug->sell(3);
    echo "Sold 3 mugs. Left: " . $mug->stock;
} catch (mixed $error) {
    echo "Order failed: " . strval($error);
}

$label = match ($mug->status()) {
    StockStatus::InStock => "Available",
    StockStatus::LowStock => "Low stock",
    StockStatus::SoldOut => "Sold out",
};
echo "Status: $label";

try {
    $mug->sell(10);
} catch (mixed $error) {
    echo "Order failed: " . strval($error);
}`,
      solutionCode: `<?php

enum StockStatus {
    InStock;
    LowStock;
    SoldOut;
}

class Product {
    public string $name;
    public int $stock;

    public function __construct(string $name, int $stock) {
        $this->name = $name;
        $this->stock = $stock;
    }

    public function sell(int $quantity): void {
        if ($quantity <= 0) {
            throw "Quantity must be positive";
        }

        if ($quantity > $this->stock) {
            throw "Not enough stock";
        }

        $this->stock = $this->stock - $quantity;
    }

    public function status(): StockStatus {
        if ($this->stock == 0) {
            return StockStatus::SoldOut;
        }
        if ($this->stock <= 2) {
            return StockStatus::LowStock;
        }
        return StockStatus::InStock;
    }
}

$mug = new Product("Ceramic Mug", 5);

try {
    $mug->sell(3);
    echo "Sold 3 mugs. Left: " . $mug->stock;
} catch (mixed $error) {
    echo "Order failed: " . strval($error);
}

$label = match ($mug->status()) {
    StockStatus::InStock => "Available",
    StockStatus::LowStock => "Low stock",
    StockStatus::SoldOut => "Sold out",
};
echo "Status: $label";

try {
    $mug->sell(10);
} catch (mixed $error) {
    echo "Order failed: " . strval($error);
}`,
      expectedOutput: 'Sold 3 mugs. Left: 2\nStatus: Low stock\nOrder failed: Not enough stock',
      sampleOutput: 'Sold 3 mugs. Left: 2\nStatus: Low stock',
      hint: 'Add `if ($quantity > $this->stock) { throw "Not enough stock"; }` inside `sell()`.',
    },
    solutionWalkthrough: [
      '`StockStatus` prevents invalid status strings by naming the only three possible states.',
      '`sell()` guards against bad quantities *before* touching `$this->stock`, so stock never drops below zero.',
      'The second `try / catch` catches `"Not enough stock"` cleanly and prints a helpful message instead of crashing.',
    ],
    quiz: {
      id: 'u04-q4',
      question: 'Why should `sell()` check `$quantity > $this->stock` before subtracting?',
      options: [
        'To prevent stock from ever becoming negative or invalid.',
        'Because subtraction does not work inside classes.',
        'To make the enum print faster.',
      ],
      answer: 0,
      explanation:
        'Validating inputs before changing state guarantees your data stays truthful even when an error happens.',
    },
  },
];
