# xfel CLI dd-style size suffixes

Date: 2026-05-18
Author: 徐兴良 (xuxingliang)

## Goal

Allow xfel CLI numeric arguments (addresses, offsets, lengths, sizes) to use
`dd(1)`-style multiplicative suffixes — e.g. `xfel write 0x40000000 1M` instead
of `xfel write 0x40000000 1048576`.

## Suffix table (strict dd-compatible)

Mirrors `dd(1)` exactly. Case-sensitive. No relaxations.

| Suffix | Value      |
|--------|------------|
| `c`    | 1          |
| `w`    | 2          |
| `b`    | 512        |
| `kB`   | 1000       |
| `K`    | 1024       |
| `MB`   | 1000²      |
| `M`    | 1024²      |
| `GB`   | 1000³      |
| `G`    | 1024³      |
| `TB`   | 1000⁴      |
| `T`    | 1024⁴      |
| `PB`   | 1000⁵      |
| `P`    | 1024⁵      |
| `EB`   | 1000⁶      |
| `E`    | 1024⁶      |

Lowercase `k`/`m`/`g` are **rejected** — must be uppercase. The original
example `1m` will not parse; user must write `1M`.

Numeric prefix continues to use `strtoull(s, &end, 0)`, so `0x`, `0`, decimal
all keep working: `0x100K`, `0755`, `4096` are all valid.

## API

In `misc.h` / `misc.c`:

```c
uint64_t strtosize(const char * s);
```

Behavior:

- `NULL` or empty input → error
- Number portion parsed by `strtoull(s, &end, 0)`
- After `end`, accept exactly one entry from the suffix table above (1- or 2-char), or end-of-string. Two-char suffixes (`kB`, `MB`, ...) take precedence over one-char (`K`, `M`, ...) when both could match.
- Anything else (`1z`, `1KB`, `1k`, trailing junk) → error
- Multiplication overflow (`u64 * mult > UINT64_MAX`) → error
- Numeric overflow from `strtoull` (`ERANGE`) → error
- Error path: `fprintf(stderr, "xfel: invalid size '%s'\r\n", s); exit(1);`

Rationale for `exit(1)` over silent-zero or status-code:

- xfel is interactive — operator can retype
- Silent zero risks burning to wrong offset / wrong length
- Status code requires touching every call site; doesn't match xfel's
  laissez-faire error style elsewhere

## Scope of changes

### `misc.c` / `misc.h`

Add `strtosize()` definition + declaration.

### `main.c` — replace `strtoul`/`strtoull` with `strtosize` at:

| Command                           | Args treated as size |
|-----------------------------------|----------------------|
| `hexdump <address> <length>`      | both                 |
| `dump <address> <length>`         | both                 |
| `read32 <address>`                | address              |
| `write32 <address> <value>`       | address only (value keeps `strtoul`) |
| `read <address> <length> <file>`  | address, length      |
| `write <address> <file>`          | address              |
| `exec <address>`                  | address              |
| `spinor erase <address> <length>` | both                 |
| `spinor read <address> <length> <file>`  | both          |
| `spinor write <address> <file>`   | address              |
| `spinand markbad <block>`         | block                |
| `spinand erase <address> <length>`| both                 |
| `spinand read <address> <length> <file>` | both          |
| `spinand write <address> <file>`  | address              |
| `spinand write -k <address> <file>` | address            |
| `spinand splwrite <split-size> <address> <file>` | split-size, address |

### `chips/*.c` — replace at offset/address sites in extra commands

Files: `d1_f133.c`, `r128.c`, `v851_v853.c`, `a523_a527_t527.c`, `v821.c`.
Roughly 12 call sites total. `write32 <value>` register-value parsing keeps
`strtoul` — value is a 32-bit data word, not a size.

### `main.c` `usage()`

Add a one-line note near the top:

```
    All <address>, <length>, <size> arguments accept dd-style suffixes
    (c, w, b, kB, K, MB, M, GB, G, ...).
```

### `README.md`

Mirror the same note in the usage section.

## Out of scope

- No new tests (xfel has no test framework today). Verification by manual run
  on a few canonical inputs: `1024`, `0x100K`, `1M`, `4MB`, `0x40000000`,
  invalid `1m`, invalid `1z`.
- No support for arithmetic expressions (`1M+512`, `2*1024`).
- No relaxation of dd's case sensitivity.
- No suffix on `write32 <value>` — value semantics, not size.

## Backward compatibility

100%. Every previously-valid input (pure decimal, `0x...`, octal `0...`)
continues to parse identically. Only previously-invalid trailing characters
now have meaning.
