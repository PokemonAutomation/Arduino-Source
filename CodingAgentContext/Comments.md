# Comment Style

This codebase uses `//` comments. These conventions keep comment text aligned with the
code's 4-space indentation. Apply them to comments you write or edit; do not reformat
comments (or commented-out code) that you did not otherwise touch.

## Two spaces after `//`

Put exactly two spaces between `//` and the comment text. `//` is two characters, so
`//` plus two spaces is four - one indentation level - which lines the text up with the
4-space grid the code uses.

```cpp
//  This is the expected style.
```

Not this:

```cpp
// This is missing a space.
```

An empty comment is just `//`, with no trailing space:

```cpp
//
```

## Trailing comments

A one-line comment that follows code starts its `//` on a 4-space boundary, leaving at
least one space after the code, so it is always written `//  ` with two spaces before
the text:

```cpp
size_t total_system_memory = 0; //  in bytes
```

When several consecutive declarations in a group each carry a trailing comment, line the
comments up on 4-space tab stops - a column that is a multiple of 4 - starting at least
one space past the longest line of code in the group:

```cpp
struct OemController_State0x05_Optical{
    uint16_t position_x;    //  absolute position (Joy-Con 2 only; zeros elsewhere)
    uint16_t position_y;
    uint16_t status0;       //  low byte tracks the native coveredness/lift-off byte
    uint16_t status1;       //  lift-off distance?; semantics open
};
```

Exceptions may apply to lists that want to further align the text, or to multi-line
ASCII art that covers multiple lines after the code.

## Lists in comments

Bulleted lists put the dash at column 4 and wrap continuation lines at column 6:

```cpp
//  Every S2 controller has two input report formats:
//
//    - 0x05 (common): one shape for every controller type. This is the
//      "grip" format - what a charging grip presents for a docked Joy-Con 2
//      L+R pair, and the stable alternate used by PC tools.
//    - Native side reports 0x07/0x08/0x09/0x0A: the power-on default for
//      a standalone controller of that type.
```

Compact numbered lists put three spaces before the number, with continuations at column 6:

```cpp
//   1. Reserve a buffer to fill with the packet.
//   2. Commit the packet to the queue.
```

When numbered items are separated by blank `//` lines, the numbers indent to column 4 and
continuations to column 7 instead.

## Commented-out code

Commented-out code is not prose - do not reformat it with the two-space style above. The
whitespace after `//` is the code's own indentation, so uncommenting it leaves properly
formatted code. Obsolete commented-out code should be deleted rather than kept (see
CONTRIBUTING.md).