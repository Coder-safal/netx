# v0.1.0 release checklist

Tick each item only after doing it and seeing the result. Tagging and publishing
happen only with the maintainer's explicit approval. Status on 2026-12-15 is
shown after each item.

## 1. Source

- [x] `fix/production-readiness` is pushed to `Coder-safal/netx`.
  *Pushed on 2026-12-14; CI passed all 10 jobs on the branch.*
- [x] Every commit is authored by `Safal Bhattarai`, with no AI co-author
  trailers: `git log --format='%an <%ae>%n%b' main..fix/production-readiness`.
  *Checked on the pushed branch.*
- [ ] The branch is reviewed and merged into `main` by the maintainer.
- [x] `CMakeLists.txt` says `VERSION 0.1.0` and `netx --version` prints
  `netx 0.1.0`. *Done.*
- [ ] `packaging/debian/changelog` has the real release date in its trailer line.
  *Set to 2026-12-13; update if the release date differs.*

## 2. Continuous integration on the merge commit

*Passed on the branch head `ac627d1` on 2026-12-14 (CI run 49202196456). Confirm
again on the merge commit.*

- [x] `Build and test` passes for Ubuntu 22.04 and 24.04, Debug and Release.
- [x] `AddressSanitizer and UBSan` passes.
- [x] `cppcheck` passes.
- [x] `Production build (tests off)` passes.
- [x] `Debian package` passes on 22.04 and 24.04 (lintian, apt install, run,
  remove).
- [x] The informational `Public internet smoke test` step shows
  `netx diagnose safal.me` passing, or its failure is understood.
- [x] The informational `ubuntu:26.04` job result is recorded in VALIDATION.md.
  Ubuntu 26.04 is not claimed unless it passes.
- [x] VALIDATION.md is updated with the CI run link and results.

## 3. Manual checks on a real Ubuntu 24.04 amd64 machine

- [ ] Download the `netx-0.1.0-ubuntu-24.04-deb` artifact from that CI run.
- [ ] `sudo apt-get install ./netx-0.1.0-Linux.deb`
- [ ] `command -v netx` prints `/usr/bin/netx`; `type -a netx` shows no stale
  user-local copy.
- [ ] `netx --version`, `netx --help`, `man netx`, and tab completion work.
- [ ] `netx diagnose safal.me` passes; compare `netx dns`, `netx http`, and
  `netx tls` with `dig`, `curl -v`, and `openssl s_client` and note the results in
  VALIDATION.md.
- [ ] `sudo apt-get remove netx` removes it.

## 4. Release (needs the maintainer's approval)

- [ ] Approval given for the tag and the GitHub Release.
- [ ] Annotated tag on the merge commit: `git tag -a v0.1.0 -m "netx 0.1.0"`,
  then `git push origin v0.1.0`.
- [ ] GitHub Release `v0.1.0` created from the tag, with
  `docs/RELEASE_NOTES_v0.1.0.md` (without its draft banner) as the description.
- [ ] Asset `netx-0.1.0-Linux.deb` from the Ubuntu 24.04 package job attached,
  and its SHA-256 listed in the release description.
- [ ] Release marked as latest only after the asset is attached.

## 5. After publishing

- [ ] The README download commands work on a clean Ubuntu 24.04 machine:
  `curl -fLO …/v0.1.0/netx-0.1.0-Linux.deb` and `sudo apt-get install ./…`.
- [ ] README and VALIDATION.md no longer describe the release as unpublished.
- [ ] Release notes say "released" with the date.
