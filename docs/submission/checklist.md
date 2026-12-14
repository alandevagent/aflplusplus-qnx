# Publish and submit checklist — AFL++ for QNX

What the official rules (qnx.devpost.com/rules, read December 11, 2026) ask of this entry, and
the order to do it in. Deadline: December 15, 2026, 2:00 pm Eastern Time.

## 1. Before the repository is public
- [x] GitHub login with a token limited to the `alandevagent` organization (December 11).
- [x] Private repository `alandevagent/aflplusplus-qnx` created and `main` pushed (December 11).
      It is a new repository, not a fork of AFL++ (rules, Open-Source Contribution & Ports).
- [x] **dlt-daemon pull request first.** Opened December 13 as
      [COVESA/dlt-daemon#935](https://github.com/COVESA/dlt-daemon/pull/935). This repository contains the fix and its description
      (`upstream/dlt-daemon/`, `upstream/pr-dlt.md`), so the maintainers should see the pull
      request before or together with it. The branch `fix-v2-hex64-bounds` is already pushed to
      the fork `alandevagent/dlt-daemon` and was re-checked on December 11 (`upstream/README.md`,
      "dlt-daemon"); what is left is to open the pull request in the browser with the text of
      `upstream/pr-dlt.md` (without its first comment block).
- [x] In `README.md` ("What it found", dlt-daemon row) change "a two-line fix is prepared as a
      pull request" to "fix sent as a pull request:" with the address, and commit.
- [x] Make the repository **public** (Settings, General, Danger Zone, Change visibility), after
      the dlt-daemon pull request is open. Public since December 13.

## 2. Once it is public, check on GitHub while logged out
- [x] The "About" box shows the licence (GitHub already detects AGPL-3.0). The rules want it
      "detectable and visible".
- [x] Add a description and topics (qnx, fuzzing, aflplusplus) in "About".
- [x] `README.md` renders: the diagram, the tables, every link.
- [x] No build output (`out/`) and no saved fuzzer inputs are there.

## 3. Pull requests (optional by the rules, good for the Impact criterion)
- [x] AFL++ PR A (`unlink(NULL)`): [AFLplusplus#2966](https://github.com/AFLplusplus/AFLplusplus/pull/2966); PR B (QNX support):
      [AFLplusplus#2967](https://github.com/AFLplusplus/AFLplusplus/pull/2967). Both opened December 14.
- [ ] qnx-ports/build-files draft pull request.
- [ ] Note each address for the Devpost form ("URL of your pull request if you opened one").

## 4. Video
- [x] Made from recordings of real runs on the QNX target, following `video-script.md` (2:57; opening that says in plain words what it does added Dec 15).
      Under 3:00, English, no music, no third-party trademarks or logos, never AFL++'s status
      screen. Waits are cut and marked on screen.
- [ ] Upload to YouTube as **Public**. Put the address in place of `VIDEO_URL` in `devpost.md`.

## 5. Devpost form (from `devpost.md`)
- [ ] Category: Open-Source Contribution & Ports.
- [ ] Image gallery: the six images made from the video's scenes (3:2). The rules let judges
      score from the text, images and video alone.
- [ ] Repository URL; upstream project URL (`https://github.com/AFLplusplus/AFLplusplus`);
      pull-request URL(s); video URL.
- [ ] Best Codelab field: the codelab's address in this repository (a pull request to
      qnx/codelabs is not required for the prize).
- [ ] Description, including "Where the QNX-specific parts are" (the rules ask us to point
      reviewers to the files) and "How this entry differs from our other entry".
- [ ] Submit by December 14; the form cannot be changed after the deadline.

## 6. Afterwards
- [ ] Keep the repository public and free to use until judging ends (January 29, 2027).
- [ ] You confirm the eligibility rules yourself: 18 or older, not resident in an excluded
      country, no connection to the sponsor or the judges.
