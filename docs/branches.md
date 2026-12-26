# Branches

## Kinds of branch

**Mirror branches** are copies of someone else's work. We never commit
to them.
- `main` follows mainline U-Boot (github.com/u-boot/u-boot `main`).
  Update it with GitHub's "Sync fork" button, or:
  ```sh
  gh repo sync mbt28/u-boot -b main
  ```
- `d1-wip` is Samuel Holland's D1 branch as it was at 2e89b706
  (smaeul/u-boot). It is kept as the source of the commits in
  `upstream/sunxi-riscv` and as the base of `f133b`, and is never
  rewritten.

**Product branches** are what the board images build.
- `f1c200s`, `t113` and `f133b-mainline`, all on mainline. The last one
  sits on `upstream/sunxi-riscv`.
- `f133b` (on `d1-wip`) is the older F133-B branch.
- Each commit is one change with a full commit message: what was wrong,
  how it was found, and how it was tested.
- They are rebased, not merged, so the patches on top of the base always
  read as a clean series. A rebase is force-pushed. Before rebasing, tag
  the old state so older images can still be rebuilt:
  ```sh
  git tag f1c200s-2027.01-rc4 f1c200s
  git push origin f1c200s-2027.01-rc4
  ```

**Work branches** (`f1c200s-touch`, `t113-touch`) hold a change that has
not passed its board test. They are short-lived: after the test their
commits go into the product branch, and the branch is deleted.
`f1c200s-touch` passed its test on 2026-12-25 and is what the F1C200s
board runs; it goes into `f1c200s` next. `t113-touch` has only run in
the sandbox.

**Upstream branches** (`upstream/*`) hold patch series for mainline,
exactly as they were mailed. A new version of a series (v2, v3, ...) is
rebased, and the version sent is tagged, for example
`upstream/suniv-v1`. When a series is merged in mainline, its branch is
deleted, and the product branch loses those commits at its next rebase.

## Moving a product branch to a new mainline release

1. Sync `main`, and fetch the release tag.
2. Tag the current state of the branch (see above).
3. `git rebase --onto vYYYY.MM <old base> f1c200s`, fixing conflicts in
   the patch they belong to.
4. Check each commit (see [testing.md](testing.md)):
   - it builds with `KCFLAGS=-Werror`
   - the product configuration still has every option it had before:
     mainline renames and drops options between releases, and a missing
     option disappears without an error
   - the binary still fits its slot on the boot media
5. Boot it on the board before any image uses it.
6. Force-push the branch, then update the image's U-Boot reference.

## Naming

| Pattern | Example | Meaning |
|---|---|---|
| `<board>` | `f1c200s` | Product branch |
| `<board>-<topic>` | `f1c200s-touch` | Work branch |
| `upstream/<topic>` | `upstream/cedit` | Series for mainline |
| `<board>-<base>` (tag) | `f1c200s-2027.01-rc4` | Product state before a rebase |
| `upstream/<topic>-vN` (tag) | `upstream/cedit-v1` | Series version as mailed |

## Commits

- Author: the person who wrote the change. Changes taken from elsewhere
  keep their author and Signed-off-by.
- Patches for mainline follow U-Boot's rules (`doc/develop/sending_patches.rst`):
  - a `subsystem: summary` subject line
  - a message saying why the change is needed
  - `scripts/checkpatch.pl` clean
  - one change per patch
- Debug-only patches say so in the subject (`(debug)`) and sit behind
  their own Kconfig option, off by default.
