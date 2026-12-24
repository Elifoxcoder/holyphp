# Contracts in the C and freestanding backend

The C backend accepts `//@ in` and `//@ out` immediately before a
defined, non-exported free function. It checks integer comparisons joined with `&&` or
`||`. Parameters and return values must use explicit unsigned integer
types. Unproved obligations are compilation errors.

The checker supports literal arguments, unsigned variable ranges, simple
casts, guards, and propagation of verified return ranges. Output proofs
support pure return/if bodies or functions whose returns are all integer
literals. Methods, arbitrary arithmetic and general mutable bodies with
nonliteral returns are currently rejected for output contracts. The
self-hosted compiler has a separate, more extensive prover.

Example

```php
//@ in $size <= 255
function checked_name_size(u32 $size): u32 {
    return $size;
}

function caller(u32 $size): u32 {
    if ($size <= 255) {
        return checked_name_size($size);
    }
    return 0;
}
```

Run the C-backend regression checks with
`HPHP=./hphp bash tests/freestanding-contracts.sh`.
Raw memory addresses are integers. Contracts on their numeric values do
not establish pointer validity or ownership.
