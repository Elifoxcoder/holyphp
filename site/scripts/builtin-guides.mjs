/**
 * Curated, deep PHP.net/Rustdoc-grade reference guides for HolyPHP's
 * most commonly used built-in functions.
 *
 * Keys MUST match entries in packages/extension/hphp/data/builtins.json.
 * Every example with runnable !== false is validated against `hphp run`.
 */
export const BUILTIN_GUIDES = {
  // ---------------- Output & Formatting ----------------
  print: {
    summary: 'Outputs text or a value to standard output without automatically appending a trailing newline, with optional terminal colour highlighting.',
    behavior: [
      'Unlike echo — which adds a newline automatically in HolyPHP — print() leaves the cursor right after the last printed byte. This makes it ideal for building a line piece by piece, drawing inline progress bars, or printing prompts before reading input.',
      'Pass one of the built-in ANSI colour constants (RED, GREEN, YELLOW, BLUE, MAGENTA, CYAN, WHITE, BLACK) as the optional second argument to highlight status messages directly in the terminal.',
    ],
    notes: [
      'In HolyPHP, echo "Hello"; prints a trailing newline automatically. Use print("Hello"); when you specifically want no newline.',
      'Values that are not strings are converted using their standard text representation before writing to stdout.',
    ],
    errors: [],
    returns: 'Returns 1 (or the printed byte count depending on backend), allowing print() to be used anywhere an expression is expected.',
    examples: [
      {
        title: 'Building a single line with multiple print() calls',
        code: `<?php\nprint("Status: ");\nprint("OK");\nprintln("");`,
        output: 'Status: OK',
        runnable: true,
      },
      {
        title: 'Printing coloured output',
        code: `<?php\nprintln("Build succeeded", GREEN);\nprintln("Warning: cache cold", YELLOW);`,
        output: 'Build succeeded\nWarning: cache cold',
        note: 'Terminal colour constants wrap the text in ANSI escape codes.',
        runnable: true,
      },
    ],
  },
  println: {
    summary: 'Prints a value followed by a newline to standard output, optionally wrapped in a terminal ANSI colour.',
    behavior: [
      'println() is the clearest way to emit a single complete line of output. Calling println("") writes a blank line.',
      'When you pass a colour constant such as GREEN, RED, YELLOW, CYAN, or BLUE as the second argument, the runtime emits ANSI colour codes around the text so terminal output stays readable without manual escape sequences.',
    ],
    notes: [
      'Colour constants are plain integer constants defined by the runtime (e.g. GREEN, RED, BLUE).',
      'Prefer echo or println() for normal line-based output and print() when you must stay on the same line.',
    ],
    errors: [],
    returns: 'Void / no meaningful return value; writes directly to stdout.',
    examples: [
      {
        title: 'Printing plain lines',
        code: `<?php\nprintln("First line");\nprintln("Second line");`,
        output: 'First line\nSecond line',
        runnable: true,
      },
      {
        title: 'Status messages with colour constants',
        code: `<?php\nprintln("PASS: 12 tests", GREEN);\nprintln("INFO: ready", CYAN);`,
        output: 'PASS: 12 tests\nINFO: ready',
        runnable: true,
      },
    ],
  },
  input: {
    summary: 'Displays an optional prompt and reads a single line of text from standard input (stdin).',
    behavior: [
      'input() writes the prompt (if provided) without a newline, blocks until the user presses Enter or EOF is reached, and returns the line with its trailing newline stripped.',
      'An optional colour constant can be passed as the second argument to style interactive CLI prompts.',
    ],
    notes: [
      'Always returns a string; convert numeric answers explicitly with intval() or floatval() after validating the text.',
      'Because input() blocks waiting for interactive stdin, examples are shown read-only in the browser playground.',
    ],
    errors: [
      'Returns an empty string when stdin reaches EOF immediately.',
    ],
    returns: 'The line read from stdin as a string, without the trailing newline character.',
    examples: [
      {
        title: 'Interactive greeting prompt',
        code: `<?php\n$name = input("Your name: ");\nprintln("Hello, " . $name . "!");`,
        note: 'Run locally with `hphp run prompt.hphp`.',
        runnable: false,
      },
    ],
  },
  sprintf: {
    summary: 'Builds and returns a formatted string using printf-style placeholders (%s, %d, %f, %.2f, %x, and more).',
    behavior: [
      'Placeholder tokens in the format string are substituted left to right with the remaining arguments: %s formats a string, %d a signed integer, %f a floating-point number (use %.2f to pin decimal places), %x / %X hexadecimal, and %% emits a literal percent sign.',
      'Width and zero-padding modifiers such as %05d or %-10s work cleanly for aligning tables, log lines, and identifiers.',
    ],
    notes: [
      'Use sprintf() when you want to store or compose the formatted string; use printf() if you want to print it immediately.',
      'Escape a literal percent sign as %% whenever your format string contains percentages.',
    ],
    errors: [
      'Passing fewer arguments than placeholders leaves missing values formatted as empty/zero defaults.',
    ],
    returns: 'The newly constructed formatted string.',
    examples: [
      {
        title: 'Formatting metrics and percentages',
        code: `<?php\n$passed = 18;\n$total = 20;\n$pct = ($passed / $total) * 100.0;\n$line = sprintf("Passed %d/%d (%.1f%%)", $passed, $total, $pct);\necho $line;`,
        output: 'Passed 18/20 (90.0%)',
        runnable: true,
      },
      {
        title: 'Zero-padding identifiers',
        code: `<?php\nfor ($i = 1; $i <= 3; $i++) {\n    echo sprintf("order-%04d", $i);\n}`,
        output: 'order-0001\norder-0002\norder-0003',
        runnable: true,
      },
    ],
  },
  printf: {
    summary: 'Formats values using printf-style placeholders and prints the result immediately to standard output.',
    behavior: [
      'printf() accepts the same format specifiers as sprintf() (%s, %d, %f, %.2f, %x, %%).',
      'Unlike echo, printf() does not add an automatic newline unless you include \\n at the end of the format string.',
    ],
    notes: [
      'Include \\n explicitly when printing one formatted record per line.',
    ],
    errors: [],
    returns: 'Returns the number of bytes written to stdout.',
    examples: [
      {
        title: 'Aligned invoice line items',
        code: `<?php\nprintf("Item: %s | Qty: %d | Total: %.2f\\n", "Coffee", 2, 7.5);\nprintf("Item: %s | Qty: %d | Total: %.2f\\n", "Muffin", 1, 3.25);`,
        output: 'Item: Coffee | Qty: 2 | Total: 7.50\nItem: Muffin | Qty: 1 | Total: 3.25',
        runnable: true,
      },
    ],
  },
  var_dump: {
    summary: 'Prints detailed type and value information for one or more variables to help inspect data while debugging.',
    behavior: [
      'var_dump() recursively inspects arrays and scalars, displaying exact runtime types (int, float, bool, string, null, array) and string byte lengths.',
      'This is especially useful when debugging surprising type differences such as "42" (string) versus 42 (int), or empty string versus null versus false.',
    ],
    notes: [
      'Prefer var_dump() over echo when inspecting arrays, booleans, or null values, since it makes the exact type unmistakable.',
    ],
    errors: [],
    returns: 'Writes directly to stdout and returns nothing useful (void).',
    examples: [
      {
        title: 'Inspecting mixed values',
        code: `<?php\n$user = ["name" => "Ada", "active" => true, "score" => 99];\nvar_dump($user);`,
        runnable: true,
      },
      {
        title: 'Distinguishing string vs int',
        code: `<?php\nvar_dump("42");\nvar_dump(42);\nvar_dump(false);`,
        runnable: true,
      },
    ],
  },
  print_r: {
    summary: 'Prints a human-readable representation of a value, especially useful for inspecting nested arrays.',
    behavior: [
      'print_r() formats arrays as indented key => value trees without the verbose type annotations produced by var_dump().',
      'Pass true as the optional second argument to capture the formatted string instead of printing it immediately.',
    ],
    notes: [
      'Because print_r() omits types, use var_dump() if you need to tell null, false, and "" apart.',
    ],
    errors: [],
    returns: 'Prints to stdout and returns true by default, or returns the formatted string when the second argument is true.',
    examples: [
      {
        title: 'Printing a structured array',
        code: `<?php\n$cfg = ["host" => "127.0.0.1", "ports" => [80, 443]];\nprint_r($cfg);`,
        runnable: true,
      },
    ],
  },

  // ---------------- Strings ----------------
  strlen: {
    summary: 'Returns the length of a string measured in bytes.',
    behavior: [
      'Strings in HolyPHP are raw UTF-8 byte sequences. For plain ASCII letters, digits, and punctuation, each character occupies exactly 1 byte so strlen() matches the visible character count.',
      'For multi-byte UTF-8 characters (such as accented letters or emoji), strlen() counts the underlying UTF-8 bytes rather than visual characters — for example, "é" is 2 bytes and "🚀" is 4 bytes.',
    ],
    notes: [
      'Runs in O(1) time because string headers store their byte length directly.',
      'An empty string "" always has length 0.',
    ],
    errors: [],
    returns: 'Non-negative integer byte length of the string.',
    examples: [
      {
        title: 'ASCII string length',
        code: `<?php\necho strlen("HolyPHP");\necho strlen("");`,
        output: '7\n0',
        runnable: true,
      },
      {
        title: 'UTF-8 byte length vs ASCII',
        code: `<?php\necho strlen("cafe");\necho strlen("café");`,
        output: '4\n5',
        note: 'The UTF-8 character "é" occupies 2 bytes.',
        runnable: true,
      },
    ],
  },
  substr: {
    summary: 'Extracts a slice of a string starting at a byte offset, with an optional maximum byte length.',
    behavior: [
      'When $offset is non-negative, slicing begins that many bytes from the start (0 is the first byte). When $offset is negative, it counts backward from the end of the string.',
      'If $length is omitted, substr() returns everything from $offset through the end of the string. A negative $length trims that many bytes from the end.',
    ],
    notes: [
      'Offsets and lengths are byte-based (consistent with strlen() and strpos()).',
      'Always returns a new string; the original string is never modified.',
    ],
    errors: [
      'Returns an empty string when $offset is past the end of the string or $length is 0.',
    ],
    returns: 'The extracted substring.',
    examples: [
      {
        title: 'Prefix, middle, and negative tail slicing',
        code: `<?php\n$s = "HolyPHP 2.4";\necho substr($s, 0, 7);\necho substr($s, 8);\necho substr($s, -3);`,
        output: 'HolyPHP\n2.4\n2.4',
        runnable: true,
      },
      {
        title: 'Trimming a file extension using negative length',
        code: `<?php\n$file = "report.pdf";\necho substr($file, 0, -4);`,
        output: 'report',
        runnable: true,
      },
    ],
  },
  strpos: {
    summary: 'Finds the byte offset of the first occurrence of a substring inside a string, or returns false if not found.',
    behavior: [
      'Search is case-sensitive and starts at byte offset 0 unless an optional third $offset argument is provided.',
      'Always check the result with strict comparison ($pos === false or $pos !== false) because a match at the very beginning of the string returns 0, which is falsy under loose comparison.',
    ],
    notes: [
      'Use str_contains() when you only need a yes/no answer instead of the exact position.',
    ],
    errors: [
      'Returns boolean false when the needle is not present in the haystack.',
    ],
    returns: 'Zero-based integer byte offset of the first match, or false if the substring does not occur.',
    examples: [
      {
        title: 'Finding a match strictly',
        code: `<?php\n$text = "hello world";\n$pos = strpos($text, "hello");\nif ($pos !== false) {\n    echo "Found at index " . $pos;\n}\n$missing = strpos($text, "xyz");\necho $missing === false ? "not found" : "found";`,
        output: 'Found at index 0\nnot found',
        note: 'Use !== false because index 0 would look false with !=.',
        runnable: true,
      },
      {
        title: 'Starting from an offset',
        code: `<?php\n$path = "/api/v1/users";\n$first = strpos($path, "/");\n$second = strpos($path, "/", $first + 1);\necho $second;`,
        output: '4',
        runnable: true,
      },
    ],
  },
  str_replace: {
    summary: 'Replaces every occurrence of a search string (or array of search strings) with a replacement inside a subject string.',
    behavior: [
      'Matching is case-sensitive and replaces all non-overlapping occurrences from left to right. The original string is left untouched; a new string is returned.',
      'When arrays are passed for $search and $replace, replacements are applied sequentially pair by pair.',
    ],
    notes: [
      'For literal text replacement, str_replace() is simpler and faster than preg_replace().',
    ],
    errors: [],
    returns: 'The updated string with all matching occurrences replaced.',
    examples: [
      {
        title: 'Simple text replacement',
        code: `<?php\necho str_replace("world", "HolyPHP", "hello world");`,
        output: 'hello HolyPHP',
        runnable: true,
      },
      {
        title: 'Replacing multiple tokens at once',
        code: `<?php\n$tpl = "Hi {name}, welcome to {city}!";\n$msg = str_replace(["{name}", "{city}"], ["Ada", "Zurich"], $tpl);\necho $msg;`,
        output: 'Hi Ada, welcome to Zurich!',
        runnable: true,
      },
    ],
  },
  str_contains: {
    summary: 'Checks whether a string contains a given substring (case-sensitive).',
    behavior: [
      'Returns true if $needle appears anywhere inside $haystack, and false otherwise.',
      'Prefer str_contains() over strpos() !== false when you do not need the match offset — it communicates intent clearly and avoids the index-0 falsy bug.',
    ],
    notes: [
      'An empty $needle matches every string and returns true.',
    ],
    errors: [],
    returns: 'Boolean true if the substring is found, false otherwise.',
    examples: [
      {
        title: 'Checking for substrings',
        code: `<?php\n$msg = "Compiled cleanly in 12 ms";\necho str_contains($msg, "cleanly") ? "yes" : "no";\necho str_contains($msg, "error") ? "yes" : "no";`,
        output: 'yes\nno',
        runnable: true,
      },
    ],
  },
  str_starts_with: {
    summary: 'Checks whether a string begins with a given prefix (case-sensitive).',
    behavior: [
      'Compares the leading bytes of $haystack against $needle without allocating a substring.',
    ],
    notes: [
      'An empty prefix "" always returns true.',
    ],
    errors: [],
    returns: 'Boolean true if $haystack starts with $needle, false otherwise.',
    examples: [
      {
        title: 'Routing by URL prefix',
        code: `<?php\n$path = "/api/users";\necho str_starts_with($path, "/api/") ? "API route" : "Web page";`,
        output: 'API route',
        runnable: true,
      },
    ],
  },
  str_ends_with: {
    summary: 'Checks whether a string ends with a given suffix (case-sensitive).',
    behavior: [
      'Compares the trailing bytes of $haystack against $needle directly without copying.',
    ],
    notes: [
      'An empty suffix "" always returns true.',
    ],
    errors: [],
    returns: 'Boolean true if $haystack ends with $needle, false otherwise.',
    examples: [
      {
        title: 'Checking a file extension',
        code: `<?php\n$file = "main.hphp";\necho str_ends_with($file, ".hphp") ? "HolyPHP source" : "Other";`,
        output: 'HolyPHP source',
        runnable: true,
      },
    ],
  },
  explode: {
    summary: 'Splits a string into an array of substrings wherever a delimiter occurs.',
    behavior: [
      'Every occurrence of $separator acts as a split boundary and is removed from the resulting pieces. Consecutive separators produce empty string elements in the result.',
      'Passing an empty separator ("") splits the string into single UTF-8 characters safely (for example explode("", "café")).',
    ],
    notes: [
      'This is the inverse of implode(), which joins an array of strings back together.',
    ],
    errors: [],
    returns: 'An indexed array of string segments.',
    examples: [
      {
        title: 'Splitting a comma-separated list',
        code: `<?php\n$parts = explode(",", "red,green,blue");\necho count($parts);\necho $parts[1];`,
        output: '3\ngreen',
        runnable: true,
      },
      {
        title: 'Splitting into single UTF-8 characters',
        code: `<?php\n$chars = explode("", "café");\necho implode("-", $chars);`,
        output: 'c-a-f-é',
        runnable: true,
      },
    ],
  },
  implode: {
    summary: 'Joins the elements of an array into a single string separated by a glue string.',
    behavior: [
      'Non-string elements in the array are converted to strings and concatenated with $separator placed strictly between adjacent items (no leading or trailing separator).',
    ],
    notes: [
      'Joining an empty array returns an empty string "".',
    ],
    errors: [],
    returns: 'The combined string.',
    examples: [
      {
        title: 'Joining tags with commas',
        code: `<?php\n$tags = ["fast", "native", "safe"];\necho implode(", ", $tags);`,
        output: 'fast, native, safe',
        runnable: true,
      },
      {
        title: 'Joining numbers into a CSV row',
        code: `<?php\necho implode(",", [10, 20, 30]);`,
        output: '10,20,30',
        runnable: true,
      },
    ],
  },
  trim: {
    summary: 'Strips leading and trailing whitespace from both ends of a string.',
    behavior: [
      'Removes spaces (" "), tabs ("\\t"), newlines ("\\n"), carriage returns ("\\r"), and null bytes ("\\0") from the start and end. Internal whitespace is untouched.',
    ],
    notes: [
      'Use ltrim() to strip only the left edge and rtrim() to strip only the right edge.',
    ],
    errors: [],
    returns: 'A new string with leading and trailing whitespace removed.',
    examples: [
      {
        title: 'Cleaning user input whitespace',
        code: `<?php\n$raw = "  hello world  \\n";\necho "[" . trim($raw) . "]";`,
        output: '[hello world]',
        runnable: true,
      },
      {
        title: 'Trimming tabs and newlines',
        code: `<?php\n$line = "\\tHolyPHP 2.4\\r\\n";\necho trim($line);`,
        output: 'HolyPHP 2.4',
        runnable: true,
      },
    ],
  },
  ltrim: {
    summary: 'Strips whitespace (or custom characters) from the beginning (left side) of a string.',
    behavior: [
      'Leaves trailing characters at the end of the string untouched.',
    ],
    notes: [
      'Commonly used to remove leading slashes from URL paths or indentation from text lines.',
    ],
    errors: [],
    returns: 'A new string with leading matching characters removed.',
    examples: [
      {
        title: 'Removing leading spaces and slashes',
        code: `<?php\necho "[" . ltrim("   hi  ") . "]";\necho ltrim("///docs", "/");`,
        output: '[hi  ]\ndocs',
        runnable: true,
      },
    ],
  },
  rtrim: {
    summary: 'Strips whitespace (or custom characters) from the end (right side) of a string.',
    behavior: [
      'Leaves leading characters at the start of the string untouched.',
    ],
    notes: [
      'Handy for stripping trailing slashes from URLs or trailing newlines from lines read from a file.',
    ],
    errors: [],
    returns: 'A new string with trailing matching characters removed.',
    examples: [
      {
        title: 'Normalizing a URL base without trailing slash',
        code: `<?php\necho rtrim("https://hphp.ch///", "/");`,
        output: 'https://hphp.ch',
        runnable: true,
      },
    ],
  },
  strtolower: {
    summary: 'Converts ASCII uppercase letters (A–Z) in a string to lowercase (a–z).',
    behavior: [
      'Returns a new string with every ASCII uppercase letter lowercased; digits, punctuation, and whitespace are unchanged.',
    ],
    notes: [
      'Ideal for case-insensitive comparisons on HTTP headers, slugs, emails, and CLI flags.',
    ],
    errors: [],
    returns: 'The lowercased string.',
    examples: [
      {
        title: 'Normalizing an email address',
        code: `<?php\necho strtolower("Ada@Example.COM");`,
        output: 'ada@example.com',
        runnable: true,
      },
    ],
  },
  strtoupper: {
    summary: 'Converts ASCII lowercase letters (a–z) in a string to uppercase (A–Z).',
    behavior: [
      'Returns a new string with every ASCII lowercase letter uppercased; all other bytes stay untouched.',
    ],
    notes: [
      'Useful for normalizing HTTP methods ("get" -> "GET") or short status labels.',
    ],
    errors: [],
    returns: 'The uppercased string.',
    examples: [
      {
        title: 'Normalizing an HTTP method',
        code: `<?php\necho strtoupper("post");`,
        output: 'POST',
        runnable: true,
      },
    ],
  },
  str_split: {
    summary: 'Splits a string into an array of fixed-length byte chunks (1 byte each by default).',
    behavior: [
      'If the string length is not evenly divisible by $length, the last chunk contains the remaining bytes.',
    ],
    notes: [
      'For an empty string, returns an array with a single empty chunk or empty array depending on chunk size — check strlen($s) === 0 first if exact empty-array handling matters.',
    ],
    errors: [],
    returns: 'An indexed array of string chunks.',
    examples: [
      {
        title: 'Splitting a string into single characters',
        code: `<?php\n$chars = str_split("hphp");\necho implode("-", $chars);`,
        output: 'h-p-h-p',
        runnable: true,
      },
      {
        title: 'Grouping into 2-byte pairs',
        code: `<?php\n$pairs = str_split("AABBCC", 2);\necho implode(" ", $pairs);`,
        output: 'AA BB CC',
        runnable: true,
      },
    ],
  },
  str_pad: {
    summary: 'Pads a string on the right until it reaches a target length.',
    behavior: [
      'If the string is already at least $len bytes long, it is returned unchanged.',
      'The optional $pad string (default " ") repeats on the right and is truncated to fit the exact target width.',
    ],
    notes: [
      'Use sprintf("%05d", $n) when you want left-side zero-padding for numbers.',
    ],
    errors: [],
    returns: 'The right-padded string.',
    examples: [
      {
        title: 'Padding a label to fixed width',
        code: `<?php\necho "[" . str_pad("hi", 6, ".") . "]";\necho "[" . str_pad("ok", 5) . "]";`,
        output: '[hi....]\n[ok   ]',
        runnable: true,
      },
    ],
  },
  str_repeat: {
    summary: 'Repeats a string a specified number of times and returns the concatenated result.',
    behavior: [
      'Repeating a string 0 times returns the empty string "".',
    ],
    notes: [
      'Useful for drawing terminal dividers, indentation spaces, or simple test fixtures.',
    ],
    errors: [],
    returns: 'The repeated string.',
    examples: [
      {
        title: 'Drawing a horizontal rule',
        code: `<?php\necho str_repeat("=", 12);\necho str_repeat("ab", 3);`,
        output: '============\nababab',
        runnable: true,
      },
    ],
  },
  chr: {
    summary: 'Returns a single-byte string corresponding to a numeric ASCII/byte code (0–255).',
    behavior: [
      'The value is masked to the low byte (0–255). For example, 65 produces "A", 97 produces "a", and 10 produces a newline "\\n".',
    ],
    notes: [
      'chr() is the inverse of ord().',
    ],
    errors: [],
    returns: 'A 1-byte string containing the requested byte value.',
    examples: [
      {
        title: 'Converting byte codes to characters',
        code: `<?php\necho chr(65) . chr(66) . chr(67);`,
        output: 'ABC',
        runnable: true,
      },
    ],
  },
  ord: {
    summary: 'Returns the unsigned byte value (0–255) of the first byte of a string.',
    behavior: [
      'Only the very first byte ($s[0]) is inspected. For an empty string, ord("") returns 0.',
    ],
    notes: [
      'ord() is the inverse of chr(), and is commonly used in parsers, lexers, and checksums.',
    ],
    errors: [],
    returns: 'Integer byte value in the range 0..255.',
    examples: [
      {
        title: 'Reading ASCII byte codes',
        code: `<?php\necho ord("A");\necho ord("0");`,
        output: '65\n48',
        runnable: true,
      },
    ],
  },
  number_format: {
    summary: 'Formats a number with grouped thousands and a fixed number of decimal places.',
    behavior: [
      'Default separators use a period (.) for decimals and a comma (,) for thousands, matching English financial formatting.',
      'Pass custom decimal and thousands separators to localize output (for example "," and " " or ".").',
    ],
    notes: [
      'The return value is a display string — keep the original int/float for any further arithmetic.',
    ],
    errors: [],
    returns: 'The formatted numeric string.',
    examples: [
      {
        title: 'Formatting currency and large counts',
        code: `<?php\necho number_format(304000);\necho number_format(1234.5, 2);`,
        output: '304,000\n1,234.50',
        runnable: true,
      },
    ],
  },

  // ---------------- Arrays ----------------
  count: {
    summary: 'Counts the number of elements in an array (or the byte length of a string).',
    behavior: [
      'Works on both indexed lists ([10, 20, 30]) and associative key-value maps (["a" => 1, "b" => 2]).',
      'Runs in constant O(1) time using the container header length.',
    ],
    notes: [
      'Use strlen() when measuring strings explicitly so readers know you expect text rather than a list.',
    ],
    errors: [],
    returns: 'Non-negative integer element count.',
    examples: [
      {
        title: 'Counting list and map items',
        code: `<?php\necho count([10, 20, 30]);\necho count(["name" => "Ada", "role" => "admin"]);`,
        output: '3\n2',
        runnable: true,
      },
      {
        title: 'Checking if a list is empty',
        code: `<?php\n$items = [];\necho count($items) === 0 ? "empty" : "has items";`,
        output: 'empty',
        runnable: true,
      },
    ],
  },
  array_push: {
    summary: 'Appends one or more elements to the end of an array in place.',
    behavior: [
      'Modifies the target array directly (passed by reference) and returns the new total number of elements.',
      'For appending a single item, $arr[] = $value; achieves the same result without a function call.',
    ],
    notes: [
      'Because the array is mutated in place, avoid passing a literal array like array_push([1, 2], 3).',
    ],
    errors: [],
    returns: 'New integer count of elements in the array.',
    examples: [
      {
        title: 'Appending items to a list',
        code: `<?php\n$nums = [1, 2];\n$len = array_push($nums, 3, 4);\necho $len;\necho implode(",", $nums);`,
        output: '4\n1,2,3,4',
        runnable: true,
      },
    ],
  },
  array_pop: {
    summary: 'Removes and returns the last element from an array.',
    behavior: [
      'Shortens the array by one element in place. If the array is empty, returns null.',
    ],
    notes: [
      'Pairs with array_push() to implement a stack (LIFO).',
    ],
    errors: [
      'Returns null when called on an empty array.',
    ],
    returns: 'The removed last element, or null if the array was empty.',
    examples: [
      {
        title: 'Popping from a stack',
        code: `<?php\n$stack = ["a", "b", "c"];\n$last = array_pop($stack);\necho $last;\necho implode(",", $stack);`,
        output: 'c\na,b',
        runnable: true,
      },
    ],
  },
  array_shift: {
    summary: 'Removes and returns the first element from an array, re-indexing numeric keys starting from 0.',
    behavior: [
      'All remaining numeric keys shift down by one position. String keys are preserved.',
    ],
    notes: [
      'Because shifting re-indexes the array, it is O(n). For heavy FIFO queues, consider a ring buffer (import "ringbuffer").',
    ],
    errors: [
      'Returns null when the array is empty.',
    ],
    returns: 'The removed first element, or null if empty.',
    examples: [
      {
        title: 'Removing the head item',
        code: `<?php\n$queue = ["first", "second", "third"];\n$head = array_shift($queue);\necho $head;\necho implode(",", $queue);`,
        output: 'first\nsecond,third',
        runnable: true,
      },
    ],
  },
  array_unshift: {
    summary: 'Prepends one or more elements to the beginning of an array in place.',
    behavior: [
      'Existing numeric keys are shifted upward to make room at index 0. String keys stay unchanged.',
    ],
    notes: [
      'Runs in O(n) time because existing elements move.',
    ],
    errors: [],
    returns: 'New integer element count.',
    examples: [
      {
        title: 'Prepending items',
        code: `<?php\n$items = ["b", "c"];\narray_unshift($items, "a");\necho implode(",", $items);`,
        output: 'a,b,c',
        runnable: true,
      },
    ],
  },
  array_map: {
    summary: 'Applies a callback function to every element of an array and returns a new array containing the transformed results.',
    behavior: [
      'Does not mutate the input array. Every element is passed to the closure $fn, and the returned value takes the corresponding slot in the output array.',
    ],
    notes: [
      'Arrow functions (fn($x) => $x * 2) keep simple transformations concise and readable.',
    ],
    errors: [],
    returns: 'A new array containing the transformed values.',
    examples: [
      {
        title: 'Squaring numbers with an arrow closure',
        code: `<?php\n$squares = array_map(fn($x) => $x * $x, [1, 2, 3, 4]);\necho implode(",", $squares);`,
        output: '1,4,9,16',
        runnable: true,
      },
      {
        title: 'Normalizing strings in a list',
        code: `<?php\n$upper = array_map(fn($s) => strtoupper(trim($s)), [" hi ", " ada"]);\necho implode(",", $upper);`,
        output: 'HI,ADA',
        runnable: true,
      },
    ],
  },
  array_filter: {
    summary: 'Returns a new array containing only the elements that satisfy a predicate callback.',
    behavior: [
      'Every element is passed to the callback; elements for which it returns true are kept. If no callback is given, falsy values (false, 0, "", null) are dropped.',
    ],
    notes: [
      'Wrap the result in array_values() if you want guaranteed contiguous 0..n-1 numeric indices.',
    ],
    errors: [],
    returns: 'A new filtered array.',
    examples: [
      {
        title: 'Keeping even numbers',
        code: `<?php\n$evens = array_values(array_filter([1, 2, 3, 4, 5, 6], fn($n) => $n % 2 === 0));\necho implode(",", $evens);`,
        output: '2,4,6',
        runnable: true,
      },
    ],
  },
  array_reduce: {
    summary: 'Folds an array down to a single value by repeatedly applying a reducer callback with an accumulator.',
    behavior: [
      'On each element, the callback receives ($carry, $item) and returns the next $carry value. Starts with $initial (or null if omitted).',
    ],
    notes: [
      'Always provide an explicit initial value (such as 0 or "") so empty arrays produce a predictable result.',
    ],
    errors: [],
    returns: 'The final accumulated value.',
    examples: [
      {
        title: 'Summing prices in a cart',
        code: `<?php\n$total = array_reduce([12, 8, 5], fn($acc, $p) => $acc + $p, 0);\necho $total;`,
        output: '25',
        runnable: true,
      },
    ],
  },
  array_merge: {
    summary: 'Merges one or more arrays into a new array without modifying any of the inputs.',
    behavior: [
      'Numeric-indexed values are appended sequentially and re-indexed from 0. For string keys, values from later arrays overwrite earlier ones with the same key.',
    ],
    notes: [
      'Great for layering default settings with user overrides: array_merge($defaults, $overrides).',
    ],
    errors: [],
    returns: 'The newly merged array.',
    examples: [
      {
        title: 'Merging default options with overrides',
        code: `<?php\n$defaults = ["timeout" => 30, "retries" => 2];\n$cfg = array_merge($defaults, ["retries" => 5]);\necho $cfg["timeout"] . "," . $cfg["retries"];`,
        output: '30,5',
        runnable: true,
      },
    ],
  },
  array_slice: {
    summary: 'Extracts a contiguous slice of an array without modifying the original array.',
    behavior: [
      'A negative $offset counts from the end of the array. Omitting $length returns all items through the end.',
    ],
    notes: [
      'Numeric indices in the returned slice are re-indexed starting from 0 unless preserved.',
    ],
    errors: [],
    returns: 'A new array containing the requested slice.',
    examples: [
      {
        title: 'Taking a page of results',
        code: `<?php\n$items = ["a", "b", "c", "d", "e"];\n$page = array_slice($items, 1, 3);\necho implode(",", $page);`,
        output: 'b,c,d',
        runnable: true,
      },
    ],
  },
  array_keys: {
    summary: 'Returns a list containing all keys from an associative or indexed array.',
    behavior: [
      'Preserves the insertion order of the original array.',
    ],
    notes: [
      'Use array_values() when you need the values instead of the keys.',
    ],
    errors: [],
    returns: 'Indexed array of keys.',
    examples: [
      {
        title: 'Listing map keys',
        code: `<?php\n$user = ["id" => 1, "name" => "Ada", "role" => "dev"];\necho implode(",", array_keys($user));`,
        output: 'id,name,role',
        runnable: true,
      },
    ],
  },
  array_values: {
    summary: 'Returns all values from an array re-indexed consecutively starting at 0.',
    behavior: [
      'Drops string keys and closes gaps in numeric keys (commonly used right after array_filter()).',
    ],
    notes: [
      'Original value order is preserved.',
    ],
    errors: [],
    returns: 'Zero-indexed list of values.',
    examples: [
      {
        title: 'Re-indexing a filtered list',
        code: `<?php\n$map = ["x" => 10, "y" => 20];\necho implode(",", array_values($map));`,
        output: '10,20',
        runnable: true,
      },
    ],
  },
  array_key_exists: {
    summary: 'Checks whether a key is defined in an array — even when its stored value is null.',
    behavior: [
      'Unlike isset($arr[$k]), which returns false when the value is null, array_key_exists() returns true as long as the key exists.',
    ],
    notes: [
      'Use array_key_exists() whenever null is a meaningful value in your map.',
    ],
    errors: [],
    returns: 'Boolean true if the key exists, false otherwise.',
    examples: [
      {
        title: 'Distinguishing a null value from a missing key',
        code: `<?php\n$row = ["middle" => null];\necho array_key_exists("middle", $row) ? "present" : "missing";\necho array_key_exists("suffix", $row) ? "present" : "missing";`,
        output: 'present\nmissing',
        runnable: true,
      },
    ],
  },
  in_array: {
    summary: 'Checks whether a value exists anywhere in an array.',
    behavior: [
      'Performs a linear scan over the array values. Pass true as the optional third argument for strict type-and-value comparison (===).',
    ],
    notes: [
      'For large repeated membership checks, use an associative map or import "set" for O(1) lookups.',
    ],
    errors: [],
    returns: 'Boolean true if found, false otherwise.',
    examples: [
      {
        title: 'Allow-list check with strict mode',
        code: `<?php\n$roles = ["admin", "editor", "viewer"];\necho in_array("editor", $roles, true) ? "allowed" : "denied";`,
        output: 'allowed',
        runnable: true,
      },
    ],
  },
  array_unique: {
    summary: 'Removes duplicate values from an array while keeping the first occurrence of each.',
    behavior: [
      'Preserves order of first appearance; wrap in array_values() if you want contiguous 0..n-1 keys.',
    ],
    notes: [
      'Useful for deduplicating tags, IDs, or log entries.',
    ],
    errors: [],
    returns: 'A new array with duplicates removed.',
    examples: [
      {
        title: 'Deduplicating a list',
        code: `<?php\n$uniq = array_values(array_unique(["a", "b", "a", "c", "b"]));\necho implode(",", $uniq);`,
        output: 'a,b,c',
        runnable: true,
      },
    ],
  },
  array_reverse: {
    summary: 'Returns a new array with elements in reverse order.',
    behavior: [
      'The original array is never modified.',
    ],
    notes: [
      'Pair with array_slice() to grab the latest N items in reverse chronological order.',
    ],
    errors: [],
    returns: 'A new reversed array.',
    examples: [
      {
        title: 'Reversing a list',
        code: `<?php\necho implode(",", array_reverse([1, 2, 3, 4]));`,
        output: '4,3,2,1',
        runnable: true,
      },
    ],
  },
  sort: {
    summary: 'Sorts an array of values in ascending order in place.',
    behavior: [
      'Mutates the array passed to it directly and re-indexes numeric keys from 0.',
      'Use rsort() for descending order, ksort() to sort by key, and usort() for custom comparators.',
    ],
    notes: [
      'Sort mutates in place — copy first if you need to keep the original order.',
    ],
    errors: [],
    returns: 'Boolean true on success.',
    examples: [
      {
        title: 'Sorting numbers ascending',
        code: `<?php\n$nums = [30, 5, 12, 1];\nsort($nums);\necho implode(",", $nums);`,
        output: '1,5,12,30',
        runnable: true,
      },
    ],
  },
  usort: {
    summary: 'Sorts an array in place using a custom comparator closure returning negative, zero, or positive.',
    behavior: [
      'The comparator fn($a, $b) should return < 0 when $a comes before $b, 0 when equal, and > 0 when $a comes after $b.',
    ],
    notes: [
      'Works cleanly for sorting arrays of maps or objects by any field (e.g. score, timestamp, or name).',
    ],
    errors: [],
    returns: 'Boolean true on success.',
    examples: [
      {
        title: 'Sorting scores descending',
        code: `<?php\n$nums = [12, 42, 7, 19];\nusort($nums, fn($a, $b) => $b - $a);\necho implode(",", $nums);`,
        output: '42,19,12,7',
        runnable: true,
      },
    ],
  },
  range: {
    summary: 'Generates an array containing a sequence of integers from $start through $end (inclusive).',
    behavior: [
      'Works for both ascending ranges (range(1, 5)) and descending ranges (range(5, 1)).',
    ],
    notes: [
      'Pairs well with array_map() and array_reduce() for quick numeric sequences.',
    ],
    errors: [],
    returns: 'Indexed array of generated integers.',
    examples: [
      {
        title: 'Ascending and descending ranges',
        code: `<?php\necho implode(",", range(1, 5));\necho implode(",", range(5, 1));`,
        output: '1,2,3,4,5\n5,4,3,2,1',
        runnable: true,
      },
    ],
  },

  // ---------------- Math ----------------
  abs: {
    summary: 'Returns the non-negative absolute value of an integer or float.',
    behavior: [
      'Preserves the numeric kind: integers return integers, floats return floats.',
    ],
    notes: [
      'Commonly used to measure distance between two values: abs($a - $b).',
    ],
    errors: [],
    returns: 'Non-negative magnitude of $n.',
    examples: [
      {
        title: 'Absolute value of negative numbers',
        code: `<?php\necho abs(-42);\necho abs(-3.5);`,
        output: '42\n3.5',
        runnable: true,
      },
    ],
  },
  min: {
    summary: 'Returns the smallest value among the passed arguments or within an array.',
    behavior: [
      'Accepts either multiple scalar arguments (min(3, 1, 2)) or a single non-empty array (min([3, 1, 2])).',
    ],
    notes: [
      'Combine min() and max() to clamp a value inside a range: max($lo, min($hi, $v)).',
    ],
    errors: [],
    returns: 'The lowest value found.',
    examples: [
      {
        title: 'Finding the smallest value',
        code: `<?php\necho min(14, 3, 9);\necho min([14, 3, 9]);`,
        output: '3\n3',
        runnable: true,
      },
    ],
  },
  max: {
    summary: 'Returns the largest value among the passed arguments or within an array.',
    behavior: [
      'Accepts either multiple scalar arguments or a single array.',
    ],
    notes: [
      'Handy for enforcing a lower bound such as max(0, $remaining).',
    ],
    errors: [],
    returns: 'The highest value found.',
    examples: [
      {
        title: 'Finding the largest value',
        code: `<?php\necho max(14, 3, 9);\necho max([14, 3, 9]);`,
        output: '14\n14',
        runnable: true,
      },
    ],
  },
  round: {
    summary: 'Rounds a floating-point number to the nearest integer or to a specified number of decimal places.',
    behavior: [
      'With precision 0 (the default), rounds to the nearest whole number. Positive precision keeps that many digits after the decimal point.',
    ],
    notes: [
      'Use floor() to always round down and ceil() to always round up.',
    ],
    errors: [],
    returns: 'Rounded float value.',
    examples: [
      {
        title: 'Rounding to decimals',
        code: `<?php\necho round(3.14159, 2);\necho round(2.6);`,
        output: '3.14\n3',
        runnable: true,
      },
    ],
  },
  floor: {
    summary: 'Rounds a number down to the nearest whole number less than or equal to the input.',
    behavior: [
      'For negative numbers, floor(-1.2) evaluates to -2 (toward negative infinity, not toward zero).',
    ],
    notes: [],
    errors: [],
    returns: 'Floored numeric value.',
    examples: [
      {
        title: 'Rounding down positive and negative floats',
        code: `<?php\necho floor(3.9);\necho floor(-1.2);`,
        output: '3\n-2',
        runnable: true,
      },
    ],
  },
  ceil: {
    summary: 'Rounds a number up to the nearest whole number greater than or equal to the input.',
    behavior: [
      'Commonly used to calculate page counts: ceil($total / $perPage).',
    ],
    notes: [],
    errors: [],
    returns: 'Rounded-up numeric value.',
    examples: [
      {
        title: 'Computing total pages',
        code: `<?php\necho ceil(21 / 10.0);\necho ceil(3.01);`,
        output: '3\n4',
        runnable: true,
      },
    ],
  },
  intdiv: {
    summary: 'Performs exact integer division, discarding any fractional remainder.',
    behavior: [
      'Unlike the / operator which can produce a float when numbers do not divide evenly, intdiv() always returns a truncated int.',
    ],
    notes: [
      'Combine with % (modulo) to compute both quotient and remainder cleanly.',
    ],
    errors: [
      'Dividing by zero throws a runtime error.',
    ],
    returns: 'Integer quotient truncated toward zero.',
    examples: [
      {
        title: 'Converting seconds to minutes and seconds',
        code: `<?php\n$secs = 135;\necho intdiv($secs, 60) . "m " . ($secs % 60) . "s";`,
        output: '2m 15s',
        runnable: true,
      },
    ],
  },

  // ---------------- JSON, Encoding & Crypto ----------------
  json_encode: {
    summary: 'Serializes a HolyPHP value (array, map, string, number, bool, or null) into a JSON string.',
    behavior: [
      'Indexed sequential lists encode as JSON arrays ([1, 2, 3]), while associative maps encode as JSON objects ({"key": "value"}).',
      'Pass bitmask flags such as JSON_PRETTY_PRINT or JSON_UNESCAPED_SLASHES combined with | to control formatting.',
    ],
    notes: [
      'Strings inside JSON output are properly escaped according to RFC 8259.',
    ],
    errors: [],
    returns: 'Encoded JSON string.',
    examples: [
      {
        title: 'Encoding an associative map',
        code: `<?php\n$data = ["name" => "HolyPHP", "version" => "2.4.0", "ok" => true];\necho json_encode($data);`,
        output: '{"name":"HolyPHP","version":"2.4.0","ok":true}',
        runnable: true,
      },
      {
        title: 'Pretty-printing nested JSON',
        code: `<?php\necho json_encode(["ports" => [80, 443]], JSON_PRETTY_PRINT);`,
        runnable: true,
      },
    ],
  },
  json_decode: {
    summary: 'Parses a JSON string into native HolyPHP arrays, maps, strings, numbers, booleans, or null.',
    behavior: [
      'Decodes JSON objects directly as associative arrays ($data["key"]). An optional second boolean argument ($assoc) is accepted for compatibility.',
      'Always check the decoded result against null before indexing into nested keys when parsing untrusted input.',
    ],
    notes: [
      'Wrap JSON literals in single quotes when writing them inline in code so double quotes inside the JSON do not need escaping.',
    ],
    errors: [
      'Returns null on invalid/malformed JSON input.',
    ],
    returns: 'The decoded HolyPHP value, or null if parsing fails.',
    examples: [
      {
        title: 'Decoding a JSON object into an array',
        code: `<?php\n$raw = '{"name":"Ada","score":98}';\n$data = json_decode($raw, true);\necho $data["name"] . ": " . $data["score"];`,
        output: 'Ada: 98',
        runnable: true,
      },
    ],
  },
  base64_encode: {
    summary: 'Encodes raw bytes or text into an ASCII Base64 string.',
    behavior: [
      'Produces 4 printable ASCII characters for every 3 input bytes, padded with = characters when needed.',
    ],
    notes: [
      'Base64 is an encoding, NOT encryption — anyone can decode it back with base64_decode().',
    ],
    errors: [],
    returns: 'Base64-encoded ASCII string.',
    examples: [
      {
        title: 'Encoding and decoding text',
        code: `<?php\n$enc = base64_encode("HolyPHP");\necho $enc;\necho base64_decode($enc);`,
        output: 'SG9seVBIUA==\nHolyPHP',
        runnable: true,
      },
    ],
  },
  base64_decode: {
    summary: 'Decodes a Base64-encoded string back into its original bytes or text.',
    behavior: [
      'Reverses base64_encode() to recover the exact original byte sequence.',
    ],
    notes: [],
    errors: [
      'Invalid Base64 characters are ignored or cause decoding failure depending on strictness.',
    ],
    returns: 'Decoded string/bytes.',
    examples: [
      {
        title: 'Decoding a Base64 token',
        code: `<?php\necho base64_decode("SGVsbG8=");`,
        output: 'Hello',
        runnable: true,
      },
    ],
  },
  urlencode: {
    summary: 'Percent-encodes a string so it is safe to embed inside a URL query parameter.',
    behavior: [
      'Spaces encode as + and reserved punctuation (?, &, =, /, %) encodes as %XX hex sequences.',
    ],
    notes: [
      'Use rawurlencode() when encoding URL path segments (where spaces should become %20).',
    ],
    errors: [],
    returns: 'URL-encoded string.',
    examples: [
      {
        title: 'Building a safe query parameter',
        code: `<?php\n$q = urlencode("hello world & more");\necho "https://hphp.ch/?q=" . $q;`,
        runnable: true,
      },
    ],
  },
  urldecode: {
    summary: 'Decodes a percent-encoded URL query string (+ and %XX sequences) back to plain text.',
    behavior: [
      'Reverses urlencode(), turning + back into spaces and %XX into raw bytes.',
    ],
    notes: [],
    errors: [],
    returns: 'Decoded string.',
    examples: [
      {
        title: 'Decoding a query value',
        code: `<?php\necho urldecode("red+car%20%26%20blue");`,
        output: 'red car & blue',
        runnable: true,
      },
    ],
  },

  // ---------------- Regex ----------------
  preg_match: {
    summary: 'Tests whether a regular expression pattern matches a string and optionally captures matched groups.',
    behavior: [
      'Patterns must be wrapped in delimiters such as /.../ (for example "/^[a-z]+$/i"). Supports common modifiers like i (case-insensitive) and m (multiline).',
      'Stops after the first match. Pass a third variable ($matches) to receive the full match at index 0 and capture groups at indices 1, 2, …',
    ],
    notes: [
      'For simple literal checks, str_contains(), str_starts_with(), or str_ends_with() are faster and easier to read than regex.',
    ],
    errors: [
      'Returns 0 when there is no match, or false on an invalid regex pattern.',
    ],
    returns: '1 if the pattern matched, 0 if it did not, or false on pattern error.',
    examples: [
      {
        title: 'Capturing a version number',
        code: `<?php\n$m = [];\nif (preg_match("/v([0-9]+\\.[0-9]+)/", "HolyPHP v2.4.0", $m) === 1) {\n    echo $m[1];\n}`,
        output: '2.4',
        runnable: true,
      },
    ],
  },
  preg_replace: {
    summary: 'Searches a string with a regular expression and replaces matching segments with a replacement string.',
    behavior: [
      'Replaces all matches by default. Pass backreferences like $1 inside the replacement string to keep captured groups.',
    ],
    notes: [
      'For fixed literal substrings, prefer str_replace().',
    ],
    errors: [],
    returns: 'The updated string.',
    examples: [
      {
        title: 'Collapsing repeated whitespace',
        code: `<?php\necho preg_replace("/\\s+/", " ", "too   many\\tspaces");`,
        output: 'too many spaces',
        runnable: true,
      },
    ],
  },

  // ---------------- Types & Inspection ----------------
  isset: {
    summary: 'Checks whether a variable or array key exists and is not null.',
    behavior: [
      'Returns false for missing array keys AND for keys whose value is explicitly null. Use array_key_exists() if you need to detect null keys.',
    ],
    notes: [
      'Commonly paired with the null coalescing operator ($cfg["host"] ?? "localhost").',
    ],
    errors: [],
    returns: 'Boolean true when defined and non-null, false otherwise.',
    examples: [
      {
        title: 'Safely checking optional map fields',
        code: `<?php\n$cfg = ["port" => 8080, "tls" => null];\necho isset($cfg["port"]) ? "port set" : "no port";\necho isset($cfg["tls"]) ? "tls set" : "no tls";`,
        output: 'port set\nno tls',
        runnable: true,
      },
    ],
  },
  is_int: {
    summary: 'Returns true if a value has the runtime integer type.',
    behavior: [
      'Performs a strict runtime type check: numeric strings like "42" and floats like 42.0 return false.',
    ],
    notes: [],
    errors: [],
    returns: 'Boolean true for int values, false otherwise.',
    examples: [
      {
        title: 'Checking strict integer type',
        code: `<?php\necho is_int(42) ? "int" : "other";\necho is_int("42") ? "int" : "other";`,
        output: 'int\nother',
        runnable: true,
      },
    ],
  },
  is_string: {
    summary: 'Returns true if a value has the runtime string type.',
    behavior: [
      'Strict runtime check — numbers, booleans, arrays, and null return false.',
    ],
    notes: [],
    errors: [],
    returns: 'Boolean true for string values, false otherwise.',
    examples: [
      {
        title: 'Distinguishing strings from numbers',
        code: `<?php\necho is_string("hi") ? "string" : "other";\necho is_string(123) ? "string" : "other";`,
        output: 'string\nother',
        runnable: true,
      },
    ],
  },
  is_array: {
    summary: 'Returns true if a value is an array (list or associative map).',
    behavior: [
      'Covers both sequential lists ([1, 2, 3]) and key-value maps (["a" => 1]).',
    ],
    notes: [],
    errors: [],
    returns: 'Boolean true for arrays, false otherwise.',
    examples: [
      {
        title: 'Guarding array operations',
        code: `<?php\necho is_array([1, 2]) ? "yes" : "no";\necho is_array("text") ? "yes" : "no";`,
        output: 'yes\nno',
        runnable: true,
      },
    ],
  },
  intval: {
    summary: 'Converts a value (such as a numeric string or float) to an integer.',
    behavior: [
      'Floats are truncated toward zero (3.9 becomes 3). Strings with leading digits parse the integer prefix; non-numeric strings evaluate to 0.',
    ],
    notes: [
      'Validate user input before calling intval() if you need to reject strings like "abc" rather than silently turning them into 0.',
    ],
    errors: [],
    returns: 'Converted integer value.',
    examples: [
      {
        title: 'Converting strings and floats',
        code: `<?php\necho intval("42");\necho intval(3.99);`,
        output: '42\n3',
        runnable: true,
      },
    ],
  },
  floatval: {
    summary: 'Converts a value (such as a decimal string or integer) to a floating-point number.',
    behavior: [
      'Parses leading decimal digits from strings and returns 0.0 when no number is present.',
    ],
    notes: [],
    errors: [],
    returns: 'Converted float value.',
    examples: [
      {
        title: 'Parsing a decimal string',
        code: `<?php\necho floatval("19.95") + 0.05;`,
        output: '20',
        runnable: true,
      },
    ],
  },
  strval: {
    summary: 'Converts a scalar value into its string representation.',
    behavior: [
      'Integers and floats become decimal digits; true becomes "1", false and null become "".',
    ],
    notes: [],
    errors: [],
    returns: 'String representation of the input value.',
    examples: [
      {
        title: 'Converting a number to text',
        code: `<?php\n$s = strval(2026);\necho "Year " . $s;`,
        output: 'Year 2026',
        runnable: true,
      },
    ],
  },

  // ---------------- Filesystem, Time, SQLite & Unsafe ----------------
  file_get_contents: {
    summary: 'Reads the entire contents of a file into a single string.',
    behavior: [
      'Opens the file, reads all bytes until EOF, closes the handle, and returns the contents. Convenient for configuration files, templates, and small assets.',
    ],
    notes: [
      'For multi-gigabyte files, stream in chunks using fopen() + fread() + fclose() instead of loading everything into RAM at once.',
    ],
    errors: [
      'Returns false if the file does not exist or cannot be read.',
    ],
    returns: 'File contents as a string, or false on failure.',
    examples: [
      {
        title: 'Reading a configuration file safely',
        code: `<?php\n$text = file_get_contents("config.json");\nif ($text !== false) {\n    echo strlen($text) . " bytes read";\n}`,
        note: 'Filesystem access runs locally with `hphp run`.',
        runnable: false,
      },
    ],
  },
  file_put_contents: {
    summary: 'Writes a string directly to a file, creating it if missing or overwriting it by default.',
    behavior: [
      'Handles opening, writing, and closing the file in a single call.',
    ],
    notes: [
      'Disabled in the online playground sandbox; run locally with `hphp run`.',
    ],
    errors: [
      'Returns false if the directory does not exist or permissions deny writing.',
    ],
    returns: 'Number of bytes written, or false on failure.',
    examples: [
      {
        title: 'Saving output to a file',
        code: `<?php\n$bytes = file_put_contents("hello.txt", "Hello, HolyPHP!\\n");\necho "Wrote " . $bytes . " bytes";`,
        runnable: false,
      },
    ],
  },
  time: {
    summary: 'Returns the current Unix timestamp in whole seconds since 1970-01-01 00:00:00 UTC.',
    behavior: [
      'Ideal for measuring coarse durations, token expirations, and comparing timestamps without timezone ambiguity.',
    ],
    notes: [
      'Use hrtime() or microtime(true) for high-precision benchmarking.',
    ],
    errors: [],
    returns: 'Current Unix epoch timestamp as an integer.',
    examples: [
      {
        title: 'Printing the current Unix timestamp',
        code: `<?php\n$now = time();\necho $now > 1700000000 ? "valid epoch" : "clock skew";`,
        output: 'valid epoch',
        runnable: true,
      },
    ],
  },
  sqlite_open: {
    summary: 'Opens (or creates) an embedded SQLite database file and returns a raw handle for SQLite operations.',
    behavior: [
      'HolyPHP links SQLite directly into its runtime with zero external drivers required. A handle of 0 indicates failure to open the database.',
      'Always pair sqlite_open() with sqlite_close() when finished to flush pending pages and release file descriptors cleanly.',
    ],
    notes: [
      'Marked unsafe because the returned integer represents a raw native SQLite pointer — wrap calls inside an `unsafe { ... }` block.',
      'For high-throughput workloads, enable WAL mode (`PRAGMA journal_mode=WAL;`) right after opening.',
    ],
    errors: [
      'Returns 0 if the file path cannot be opened or created.',
    ],
    returns: 'Raw integer SQLite connection handle, or 0 on failure.',
    examples: [
      {
        title: 'Opening a local SQLite database',
        code: `<?php\nunsafe {\n    $db = sqlite_open("app.db");\n    if ($db !== 0) {\n        sqlite_exec($db, "CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY, body TEXT)");\n        sqlite_close($db);\n    }\n}`,
        note: 'Requires `unsafe { ... }` and local execution via `hphp run`.',
        runnable: false,
      },
    ],
  },
  sqlite_exec: {
    summary: 'Executes one or more SQL statements (such as CREATE TABLE, PRAGMA, INSERT, or DELETE) on an open SQLite handle.',
    behavior: [
      'Best suited for DDL statements and parameter-free SQL commands. For user-supplied values, always prefer prepared statements via sqlite_prepare() to prevent SQL injection.',
    ],
    notes: [
      'Runs against an open handle created by sqlite_open().',
    ],
    errors: [
      'Returns a non-zero SQLite error code or false if the SQL statement fails.',
    ],
    returns: 'Status code indicating whether execution succeeded.',
    examples: [
      {
        title: 'Creating a table and enabling WAL mode',
        code: `<?php\nunsafe {\n    $db = sqlite_open("app.db");\n    sqlite_exec($db, "PRAGMA journal_mode=WAL;");\n    sqlite_exec($db, "CREATE TABLE IF NOT EXISTS users (id INTEGER PRIMARY KEY, name TEXT);");\n    sqlite_close($db);\n}`,
        runnable: false,
      },
    ],
  },
  sqlite_prepare: {
    summary: 'Compiles a SQL statement with placeholders (?, :name) into a reusable prepared statement handle.',
    behavior: [
      'Prepared statements separate SQL syntax from data values, preventing SQL injection and eliminating repeated parsing overhead in hot loops.',
    ],
    notes: [
      'Marked unsafe because it returns a raw native sqlite3_stmt pointer. Always bind parameters and finalize the statement when done.',
    ],
    errors: [
      'Returns 0 if the SQL syntax is invalid or references missing tables/columns.',
    ],
    returns: 'Raw integer prepared statement handle, or 0 on error.',
    examples: [
      {
        title: 'Preparing a parameterized lookup query',
        code: `<?php\nunsafe {\n    $db = sqlite_open("app.db");\n    $stmt = sqlite_prepare($db, "SELECT name FROM users WHERE id = ?");\n    // bind, step, read columns, and finalize\n    sqlite_close($db);\n}`,
        runnable: false,
      },
    ],
  },
  malloc: {
    summary: 'Allocates a raw block of uninitialized heap memory of the given byte size.',
    behavior: [
      'Returns a raw integer memory address. Memory allocated with malloc() is NOT managed by reference counting — you must release it exactly once with free().',
    ],
    notes: [
      'Requires an `unsafe { ... }` block. Prefer normal HolyPHP arrays, strings, and classes unless you are writing low-level runtime or FFI code.',
    ],
    errors: [
      'Returns 0 if allocation fails.',
    ],
    returns: 'Raw pointer address as an integer, or 0 on failure.',
    examples: [
      {
        title: 'Allocating and freeing a raw buffer',
        code: `<?php\nunsafe {\n    $ptr = malloc(64);\n    if ($ptr !== 0) {\n        memset($ptr, 0, 64);\n        free($ptr);\n    }\n}`,
        runnable: false,
      },
    ],
  },
  free: {
    summary: 'Releases a raw heap allocation previously obtained from malloc().',
    behavior: [
      'Passing the same pointer twice (double-free) or freeing memory not returned by malloc() causes undefined behavior.',
    ],
    notes: [
      'Requires an `unsafe { ... }` block.',
    ],
    errors: [],
    returns: 'Void / no return value.',
    examples: [
      {
        title: 'Releasing a raw allocation',
        code: `<?php\nunsafe {\n    $ptr = malloc(128);\n    free($ptr);\n}`,
        runnable: false,
      },
    ],
  },
  ffi_load: {
    summary: 'Dynamically loads a shared C library (.so / .dll) at runtime for calling foreign functions via ffi_call().',
    behavior: [
      'Opens the library by name or absolute path and returns an opaque handle passed to ffi_call().',
    ],
    notes: [
      'Requires an `unsafe { ... }` block and is disabled in the online playground.',
    ],
    errors: [
      'Returns 0 if the shared library cannot be found or loaded.',
    ],
    returns: 'Raw library handle integer, or 0 on failure.',
    examples: [
      {
        title: 'Loading a system library',
        code: `<?php\nunsafe {\n    $lib = ffi_load("libm.so.6");\n    echo $lib !== 0 ? "loaded" : "missing";\n}`,
        runnable: false,
      },
    ],
  },
  ffi_call: {
    summary: 'Invokes a named C function from a library loaded with ffi_load().',
    behavior: [
      'Marshals arguments according to the declared signature and invokes the foreign symbol directly.',
    ],
    notes: [
      'Requires an `unsafe { ... }` block. Incorrect argument counts or types can crash the process.',
    ],
    errors: [],
    returns: 'Return value produced by the C function.',
    examples: [
      {
        title: 'Calling a C math symbol',
        code: `<?php\nunsafe {\n    $lib = ffi_load("libm.so.6");\n    $res = ffi_call($lib, "sqrt", 16.0);\n}`,
        runnable: false,
      },
    ],
  },
};
