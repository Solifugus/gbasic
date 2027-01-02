# gBASIC 1.1: Hierarchical Filesystem Access

**Status:** Design proposal, not final language specification  
**Draft date:** 2026-12-23  
**Target:** gBASIC 1.1; no changes required to the gBASIC 1.0 release candidate

## 1. Purpose

Extend gBASIC's existing filesystem support with hierarchical navigation, metadata projection, filtering, and optional persistent streams. The language should feel consistent with GSQL's hierarchical query model while preserving filesystem-specific meaning and existing gBASIC file I/O. Large directories and files must remain practical without unbounded memory allocation.

## 2. Design principles

1. **Compatibility first.** Preserve existing `{file}` and `{dir}` values and existing functions such as `read`, `write`, `append`, `read_at`, `overwrite`, and file iteration.
2. **Navigation is not opening.** Resolving a filesystem path creates a lightweight reference; it does not acquire a persistent operating-system file handle.
3. **Paths and streams have different identities.** An unopened reference identifies a path. An opened stream identifies an opened file instance and maintains independent cursor and access state.
4. **Iteration is not materialization.** Directory traversal and query results can be consumed incrementally through familiar `for each` semantics, similar to GSQL results.
5. **Explicit expensive operations.** Materializing, globally sorting, or snapshotting huge result sets must not occur invisibly.
6. **No forced cross-domain verbs.** Filesystem and GSQL share useful navigation/query conventions, but need not share method names or operation semantics.
7. **Predictable errors.** Concurrent mutation, unsupported OS operations, access denial, and resource exhaustion should be observable, not silently masked.

## 3. Existing capabilities to retain

The current gBASIC implementation already supports `{file}` and `{dir}` references, whole-file `read`/`write`/`append`, line-by-line streaming with `for each line in file`, bounded `read_at`, positional `overwrite`, metadata functions, and CSV record streaming. The new design should build on these rather than introduce a competing I/O system. Existing automatic opening/closing for file iteration and positional operations remains valid.

## 4. Hierarchical navigation

**Proposed conceptual form:**

```basic
folder = filesystem.home.documents
report = filesystem.home.documents.report
```

A directory expression produces a `{dir}` reference; a file expression produces a `{file}` reference. Neither expression automatically opens the underlying resource or enumerates a directory. Exact root naming, path-segment resolution, and literal/escaped segment syntax remain to be specified.

Parenthesized calls distinguish operations from names: a directory entry named `copy` is not the same expression as a `.copy(...)` method invocation. This does not by itself resolve collisions with metadata fields or names requiring escaping; see open questions.

### 4.1 Projection and filtering

The proposed syntax borrows GSQL-style curly-brace projection and square-bracket filtering, potentially at each hierarchical level. Example **illustrations only, not approved grammar**:

```basic
filesystem.home.documents{ name, size, modified }
filesystem.home.documents[ /* predicate syntax TBD */ ]
```

Projection must not implicitly read file contents. Attributes applicable to files and directories must be defined explicitly. A crucial unresolved issue is whether projection on a directory expression describes the directory itself or projects its child entries; the specification must choose an unambiguous rule consistent with GSQL.

## 5. Directory traversal and collection semantics

A directory is fundamentally a directory reference, not an eagerly allocated array. However, it should support natural `for each` traversal:

```basic
for each entry in filesystem.home.documents
    print(entry.name)
end for
```

The iterator retrieves entries incrementally and uses bounded memory for normal traversal. Filtering and per-entry metadata projection should be evaluated incrementally wherever feasible. The runtime must not switch semantic types automatically at an arbitrary directory-size threshold.

An explicit materialization operation should create a genuine gBASIC array/list with ordinary list expectations (indexing, sorting, reuse). **The name and syntax of that operation are not decided**; `.list()` is a working example only.

A live directory traversal is **not** a guaranteed snapshot. Entries added, removed, or renamed during iteration may be observed or missed according to OS behavior. The API must not promise stable ordering or repeatable index positions by default. Global ordering and consistent snapshots, if supported, require explicit cost/consistency semantics.

### 5.1 Relationship to GSQL

Use the same language-level iterable contract already familiar from GSQL query results where possible. This is interface reuse, not a claim that filesystem directories are database tables or that their underlying implementations must be identical.

## 6. Explicit persistent streams

An optional `open` operation would create a separate stream value from a `{file}` reference:

```basic
f = filesystem.home.documents.report
reader1 = f.open(/* options TBD */)
reader2 = f.open(/* options TBD */)
```

The syntax and return type above are **proposed**, not finalized. The design preference is for `open` to return a separate stream object rather than mutate the file reference into an open state. Each stream has independent cursor, mode, and buffering configuration, and supports explicit close and reliable cleanup on exceptional control flow.

This is an *additional* stateful access option. It does not replace `read_at(f, position, count)`, `overwrite(f, text, position)`, or existing implicit streaming constructs.

### 6.1 Concurrency

- Multiple independently opened readers should be supported where the OS and file-sharing permissions allow it.
- Concurrent writes, reader/writer interactions, append behavior, and locking must be specified rather than left to accidental races.
- Positional overwrite remains an explicit operation. It must not be confused with atomic whole-file replacement.
- An optional locking/sharing policy may be necessary, especially for Windows interoperability. Default modes remain an open decision.

## 7. File identity, rename, replacement, and deletion

**Proposed normative rule:** Once successfully opened, a stream continues to refer to the same underlying opened file instance. A successful rename does not redirect the stream to a new file at the old pathname, reset its position, or implicitly close it.

By contrast, an unopened `{file}` reference continues to represent its pathname and resolves it at the time of a subsequent operation. If another file later occupies that pathname, a new open can target that new file.

Platform limitations matter. In particular, Windows file-sharing flags can prohibit renaming or deleting an open file. The runtime should either arrange compatible sharing behavior where safe or surface the OS failure clearly; it must not claim rename success when the OS rejected it.

Open questions include whether a stream exposes its original path as metadata, how replacement/deletion behave on each platform, and whether identity checks are needed for path-based race avoidance.

## 8. Atomicity and durability

Retain existing atomic replacement and synchronization facilities, including `atomic_replace` and `fsync` where available. Clarify the distinction between:

- **Positional write:** modifies bytes at an offset, not transactionally atomic as a whole file.
- **Flush/sync:** requests that buffered changes be pushed to the relevant durability boundary; guarantees are platform/filesystem-dependent.
- **Atomic replacement:** changes which complete file occupies a pathname, subject to same-filesystem and OS constraints.

A persistent stream opened before replacement continues to refer to its opened file instance if the OS permits the replacement; it does not silently switch to the replacement.

## 9. Paths and portability

The final syntax must accommodate spaces, punctuation (especially periods), reserved words, Unicode, case sensitivity, Windows drives and UNC paths, absolute and relative paths, and symbolic links. Hierarchical dot notation must not make valid filesystem names inaccessible. A literal segment or indexed segment mechanism is likely required, but its spelling is undecided.

Define traversal behavior for symlinks, loops, permission failures, and cross-volume boundaries. Metadata availability and timestamps vary by platform; avoid promising universal attributes unsupported by the underlying filesystem.

## 10. Error and resource behavior

Specify errors for missing entries, permission denied, invalid mode, unsupported operations, file-sharing violations, concurrent modification when detectable, and exhausted handles. Explicit streams must be closable deterministically and cleaned up on exceptions. Directory iterators should release OS resources on loop completion, `break`, `return`, or error, consistent with existing file iteration expectations.

Avoid unexpected multi-gigabyte allocations. Explicit list materialization and sorting should document resource costs and support a sensible failure path when memory is insufficient. Do not silently truncate results.

## 11. Compatibility and rollout

This feature belongs in gBASIC **1.1**. Preserve 1.0 behavior and signatures. Introduce hierarchical filesystem expressions and any stream types behind additive syntax/runtime work. Existing `{file}` and `{dir}` references should interoperate with new navigation results. The proposal does not require changing GSQL authorization or filesystem OS permissions; security remains governed by the host process and operating system unless a future design adds explicit policy.

## 12. Proposed acceptance tests

1. Navigate to a file/directory and verify no persistent handle is opened merely by referencing it.
2. Feed a navigated `{file}` into existing read, bounded read, overwrite, and streaming operations.
3. Iterate a directory containing millions of entries without memory scaling linearly with the entry count.
4. Iterate with metadata projection/filtering without eagerly loading file contents.
5. Explicitly materialize a small directory and confirm normal list semantics; handle huge materialization failures clearly.
6. Open two streams to one file and verify independent positions and cleanup.
7. Rename an opened file (when OS sharing permits) and verify the existing stream continues on the original file instance.
8. Create a new file at the old path and verify the existing stream does not switch targets.
9. Exercise concurrent reader/writer behavior and file-sharing failures on Linux and Windows.
10. Validate names containing periods, spaces, Unicode, reserved words, and platform-specific path forms.
11. Verify cleanup on `break`, `return`, exceptions, and early termination.
12. Verify atomic replacement, positional overwrite, and sync remain distinct and preserve existing 1.0 behavior.

## 13. Decision register

| Topic | Current disposition |
|---|---|
| Hierarchical filesystem navigation | Agreed direction |
| Reuse `{file}`, `{dir}`, and existing I/O | Agreed direction |
| GSQL-inspired projection/filtering | Agreed direction; exact grammar open |
| Directory `for each` using incremental iteration | Agreed direction |
| Explicit conversion to a real list | Agreed direction; spelling open |
| `open()` returns independent stream | Preferred proposal; not formally locked |
| Open stream remains on same file after successful rename | Agreed direction |
| Concurrent writes, sharing, locking | Open |
| Directory projection: self vs children | Open |
| Path escaping and symbolic links | Open |
| Snapshot/sort guarantees | Open; no implicit snapshot or global sort recommended |
| Stream options, errors, metadata, and lifetime | Open |

## 14. Recommended next design pass

First settle the expression grammar and directory projection meaning, because these determine how programmers read the language. Next settle explicit stream signatures and default sharing/locking modes. Finally document platform-specific path and rename semantics, then turn the acceptance list into executable tests. This draft is intended for review and revision before implementation approval.

---

## 15. Assessment against the tree (added 2027-01-01)

Matthew approved this for 1.1 on 2027-01-01 with the proviso that §13's open
rows be settled **before any code**, which is also what §14 asks. This section
records what the tree already answers, so the next design pass starts from
facts rather than from the draft's own uncertainty.

### Three of the open rows already have a precedent here

**Path escaping (§13, open).** G-SQL paths solved the identical problem and
shipped it: a name a dot cannot reach is written `shop["customer"]`, the
bracket form, and `tests/run_gsql_paths.sh`'s *names* tier holds it — including
a computed name and one that collides with a reserved word like `ef_search`. So
an entry genuinely named `copy`, beside a `.copy(...)` method, is
`filesystem.home["copy"]`, and nothing new needs inventing. The same tier also
refuses a number or a filter in that position, which is the shape of the
refusal this page will want.

**Directory projection: self vs children (§13, open).** G-SQL's answer is that
**braces before a step join**, and the lexer recognizes `PATH_LBRACE` only
after a name or `]` with no `=` or comparison after the group
(`src/lexer.c`). That gives an unambiguous rule to copy rather than a choice to
make: `filesystem.home.documents{ name, size }` projects the *entries*, because
a projection sits on what the path names as a collection, and the directory
itself is described by projecting its parent — which is also the reading that
makes `for each` over the same expression mean the same thing as the
projection over it. Worth adopting explicitly, because the draft's §4.1 calls
it "a crucial unresolved issue" and the resolution is mostly already written.

**The grammar cost is known, not speculative.** `run_gsql_paths` and
`run_conditional` both assert **zero grammar conflicts** as a tier, and the
brace form was added to the lexer rather than the grammar for exactly that
reason. So "does this cost conflicts" is answerable in an afternoon by trying
it, which is the measurement the next pass should make before arguing about
spelling.

### What exists to build on, beyond §3's list

- **`stdlib/filetree.bas`** already presents a directory as a value tree
  (`scan`, `flatten`, `visible_count`, `dump`) — extracted from Studio and kept
  because it was general. It is the closest thing to this proposal already
  shipping, and the next pass should say whether the new syntax subsumes it,
  wraps it, or leaves it alone.
- `files(dir, glob)` streams entries; `read_at` / `overwrite` are the bounded
  positional pair §6.1 wants kept distinct; `atomic_replace` is the whole-file
  replacement §8 must not be confused with; `permissions`, `chmod`,
  `is_symlink`, `symlink`, `disk_space` and `temp_dir` are the metadata surface
  §4.1 would project.
- **`delete_tree` never follows a link and refuses a link as its top path**
  (`tests/run_scratch.sh`), which is the precedent for §13's symbolic-link row:
  the existing rule is "a link is not the thing it points at, and the
  destructive verb says so."

### The item this page is missing

**Native ACL inspection belongs here.** It was recorded during the identity
work (§12 of `identity_1_1_design.md`, at Matthew's instruction) as a
prospective 1.1 filesystem/runtime enhancement, including **re-checking
existing files whose permissions may have changed since they were written** —
`identity_keys_local` can assert a key file's mode on POSIX but can only
*describe* a Windows DACL, and the suite says so rather than claiming it
("the DACL half is Windows's; on this platform the mode above is the control,
and NO ACL WAS INSPECTED"). That is a filesystem-metadata gap, it has a
concrete consumer already shipped, and §4.1's projection is where it would
naturally surface.

### One caution about §5

"The runtime must not switch semantic types automatically at an arbitrary
directory-size threshold" is right, and this tree has the measurement that
explains why it matters more than it looks: **copy-on-write makes a collection
threaded through a function quadratic** (`docs/ai/UNLEARN.md`, measured at
10,000 spans 1.2 s against 100,000 flat). So an "explicit materialization"
verb is not merely about memory — a program that materializes a directory and
then passes the array through a helper per entry pays N² for it. Whatever §5's
verb ends up being called, its documentation should carry that warning, and the
acceptance tests in §12 should include a shape tier at 4× the entries under 8×
the time, as `run_chunk` and `run_trace` do.
