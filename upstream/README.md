# Pull requests to AFL++ (drafts, not opened)

Two pull requests against AFL++'s `dev` branch, as its `CONTRIBUTING.md` asks.
Both apply to `dev` at `3385f711` (2026-12-10). Each folder holds the commits as
`git format-patch` files.

| Folder | Pull request | Commits |
|---|---|---|
| `pr-a-unlink-null/` | afl-tmin, afl-analyze: do not unlink(NULL) at exit | 1 |
| `pr-b-qnx-support/` | QNX 8.0 support | 5 |

Our `patches/0006` (retry a failed `fork()` in the fork server) is not offered: it
works around a failure whose cause we have not found, and a maintainer would
rightly ask for the cause first.

## How to open them

They are opened from your own GitHub fork of AFL++. Nothing here does it for you.

```sh
git clone https://github.com/<you>/AFLplusplus && cd AFLplusplus
git remote add upstream https://github.com/AFLplusplus/AFLplusplus
git fetch upstream dev

git switch -c fix-unlink-null upstream/dev
git am /path/to/aflplusplus-qnx/upstream/pr-a-unlink-null/*.patch
git push -u origin fix-unlink-null
gh pr create --repo AFLplusplus/AFLplusplus --base dev --head <you>:fix-unlink-null \
  --title "afl-tmin, afl-analyze: do not unlink(NULL) at exit" --body-file /path/to/pr-a.md

git switch -c qnx-support upstream/dev
git am /path/to/aflplusplus-qnx/upstream/pr-b-qnx-support/*.patch
git push -u origin qnx-support
gh pr create --repo AFLplusplus/AFLplusplus --base dev --head <you>:qnx-support \
  --title "Support QNX 8.0 (cross-compiled, x86_64 and aarch64le)" --body-file /path/to/pr-b.md
```

Open PR A first: it is small, helps every platform, and PR B's test results
assume it (without it `afl-tmin` crashes at exit on QNX).

Before opening PR B, replace `A_NUMBER` in `pr-b.md` with PR A's number and
`REPO_URL` with this repository's address.

## How they were tested (2026-12-10)

- Linux (Ubuntu 24.04, gcc 13.3, LLVM 18): `dev`, `dev` + PR A and `dev` + PR B
  each built with `make all` and gave the same 64 passed, 0 failed in
  `test-basic.sh`, `test-llvm.sh` and `test-gcc-plugin.sh`.
- QNX 8.0.0 x86_64 (QEMU): `dev` + PR A + PR B built with `build.sh` (no extra
  patches) and `tests/upstream-checks.sh` gave 18 passed, 0 failed, 2 skipped.
- Both series apply to `dev` one after the other with `git am`, and AFL++'s
  formatter (clang-format 18) leaves every changed C file unchanged.
