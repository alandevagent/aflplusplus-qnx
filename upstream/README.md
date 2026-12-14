# Pull requests to other projects

## AFL++

Two pull requests against AFL++'s `dev` branch, as its `CONTRIBUTING.md` asks, both sent on
2026-12-14: [AFLplusplus#2966](https://github.com/AFLplusplus/AFLplusplus/pull/2966) (PR A) and
[AFLplusplus#2967](https://github.com/AFLplusplus/AFLplusplus/pull/2967) (PR B).
PR A was merged on 2026-12-14; PR B is in review.
Both apply to `dev` at `1da0d4aa` (2026-12-13). Each folder holds the commits as
`git format-patch` files.

| Folder | Pull request | Commits |
|---|---|---|
| `pr-a-unlink-null/` | afl-tmin, afl-analyze: do not unlink(NULL) at exit | 1 |
| `pr-b-qnx-support/` | QNX 8.0 support | 6 |

Our `patches/0006` (retry a failed `fork()` in the fork server) is not offered: it
works around a failure whose cause we have not found, and a maintainer would
rightly ask for the cause first.

### How they were opened

From a GitHub fork of AFL++ (`alandevagent/AFLplusplus`), like this:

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

`pr-b.md` names PR A by its title, so the two can be opened in either order. The texts name this
repository as `https://github.com/alandevagent/aflplusplus-qnx`.

### How they were tested (2026-12-14, on `dev` at `1da0d4aa`)

- Linux (Ubuntu 24.04, gcc 13.3, LLVM 18): `dev`, `dev` + PR A, `dev` + PR B and
  `dev` + PR A + PR B each built with `make all` and printed the same result lines in `test-basic.sh`,
  `test-llvm.sh` and `test-gcc-plugin.sh`: 66 passing checks. One check,
  "gcc_plugin denylist glob matching", fails in our setup on `dev` itself, with
  and without the patches. (On December 10, at `3385f711`, each of `dev`,
  `dev` + PR A and `dev` + PR B gave 64 passed, 0 failed.)
- QNX 8.0.0 x86_64 (QEMU): `dev` + PR A + PR B built with `build.sh` (no extra
  patches) and `tests/upstream-checks.sh` gave 18 passed, 0 failed, 2 skipped.
- The same build without PR A (`dev` + PR B) left an `afl-tmin` core file on the target
  after the checks; with PR A there was none. `dev` + PR A + PR B also builds for aarch64le
  (not run: no aarch64 target).
- Both series apply to `dev` one after the other with `git am`. `make code-format`
  (clang-format 18.1.3) changes none of the files we touch; in our setup it rewrites
  `include/xxhash.h` on `dev` itself, with and without the patches. The compiler gives no
  warning in the changed files.

### Review of PR B: single UBSan checks (2026-12-14)

A review comment on #2967 noted that `have_ubsan` is set only for `-fsanitize=undefined`,
so a QNX build with a single check such as `-fsanitize=signed-integer-overflow` got no
`-lubsan`. We confirmed it: with `afl-gcc-fast` for QNX, `-fsanitize=signed-integer-overflow`
and `-fsanitize=shift,null` failed to link (unresolved `__ubsan_handle_*`). Commit
`pr-b-qnx-support/0006` (also `patches/0007` for our own build) records whether any
`-fsanitize=` list names one of GCC's UBSan checks and links `libubsan` for it on QNX.
`have_ubsan` is left as it is, so other platforms are unchanged. Checks after the change:

- both cases link; on the QNX target the overflow build prints UBSan's "signed integer
  overflow" report. `-fsanitize=undefined` and `-fsanitize=address` still link, and QNX's
  GCC 12.2 accepts every check name in the list;
- QNX x86_64, `dev` + PR A + PR B + the fix: 18 passed, 0 failed, 2 skipped, no core files;
  our own build (`v5.03c` + `patches/0001`–`0007`): the same;
- Linux: `test-basic.sh`, `test-llvm.sh` and `test-gcc-plugin.sh` print the same result lines
  as before the fix (17, 39 and 10 passing; the denylist check as above);
- `.custom-format.py` leaves `src/afl-cc.c` unchanged; no compiler warning in it.

## COVESA dlt-daemon

`dlt-daemon/0001-*.patch` with `pr-dlt.md`: a two-line fix for a read past the end of the
payload in `dlt_message_argument_print_v2()`, found with this repository's fuzzer
(`targets/dlt-daemon-upstream/`) on the QNX target. It applies to `master` at `16ddc26`.
The same code in the v1 function is fixed by the open pull request COVESA/dlt-daemon#931,
which this one does not touch. Sent on 2026-12-13 as
[COVESA/dlt-daemon#935](https://github.com/COVESA/dlt-daemon/pull/935), merged on 2026-12-14.

```sh
git clone https://github.com/<you>/dlt-daemon && cd dlt-daemon
git remote add upstream https://github.com/COVESA/dlt-daemon
git fetch upstream master
git switch -c fix-v2-hex64-bounds upstream/master
git am /path/to/aflplusplus-qnx/upstream/dlt-daemon/*.patch
git push -u origin fix-v2-hex64-bounds
gh pr create --repo COVESA/dlt-daemon --base master --head <you>:fix-v2-hex64-bounds \
  --title "fix(dlt_common): bounds-check 64-bit argument before read in dlt_message_argument_print_v2" \
  --body-file /path/to/pr-dlt.md
```

`pr-dlt.md` names this repository as `https://github.com/alandevagent/aflplusplus-qnx`.

How it was tested (2026-12-10): the fuzzer reported the read at `dlt_common.c:5460` on
`master`; with the patch, all inputs it had saved run clean under AddressSanitizer on the QNX
target.

Checked again on 2026-12-11 before sending: `master` is still at `16ddc26`; the project's own
build and `ctest` (its CMake workflow's settings, Ubuntu 24.04) give 20 of 20 passing tests with
and without the patch; the function was called with 0 to 16 payload bytes left; the added
lines pass `clang-format-14`; and the 24 saved inputs were replayed on the QNX target (11 show
the report without the patch, none with it). The reviewers of #931 had asked for this v2 check,
which `pr-dlt.md` now says.

## qnx-ports/build-files

`../ports/AFLplusplus/` with `pr-build-files.md`: build files for AFL++ in the layout of
[qnx-ports/build-files](https://github.com/qnx-ports/build-files), offered as a **draft** pull
request because AFL++ itself needs the patches above first.

```sh
git clone https://github.com/<you>/build-files && cd build-files
git switch -c aflplusplus
cp -r /path/to/aflplusplus-qnx/ports/AFLplusplus ports/
git add ports/AFLplusplus && git commit -m "AFLplusplus: build files for QNX 8.0"
git push -u origin aflplusplus
gh pr create --draft --repo qnx-ports/build-files --head <you>:aflplusplus \
  --title "AFLplusplus: build files for QNX 8.0" --body-file /path/to/pr-build-files.md
```

Before opening it, in the copied
`ports/AFLplusplus/README.md` replace the `../../` links (they point into this repository)
with its address.

How it was tested (2026-12-10): `make -C ports/AFLplusplus install` with a staging
`INSTALL_ROOT_nto` built both CPUs in a workspace laid out as the README says; `afl-qcc` from
each `host/` folder compiled a program for its CPU.
