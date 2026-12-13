# netx engineering audit — v0.1.0 release preparation

Audit date: 2026-12-13. Audited revision: `13952fb` (`main`), before any change on
the `fix/production-readiness` branch. Fix status for each finding is recorded in
[Fix status](#fix-status) below, and test evidence in [VALIDATION.md](VALIDATION.md).

## Scope and method

Everything in the repository was read: README, CLI_SPEC, REQUIREMENTS,
ARCHITECTURE, docs/USAGE, docs/VALIDATION, the JSON schema, CMakeLists.txt, all
sources and headers (about 1,200 lines of C++), both C++ unit tests, the Python
integration fixture, the man page, bash completion, the CI workflow, and
`.gitignore`.

Environment: Ubuntu 24.04.5 LTS amd64 container, GCC 13.3, CMake 3.28,
libcurl 8.5.0 (OpenSSL backend), glibc 2.39. The container has loopback
networking but **no public internet** (the system resolver answers NXDOMAIN for
every public name), so public-target behaviour could not be observed locally.

Techniques used:

- Release and Debug builds with `-Wall -Wextra -Wpedantic` (no warnings).
- The existing CTest suite (5 entries, all passing at the audited revision).
- AddressSanitizer + UndefinedBehaviorSanitizer build running the whole suite
  (clean, including leak detection).
- Valgrind memcheck on `http`, `diagnose`, `tcp`, `ports`, `ping`, `trace`, and
  `dns --server` (no errors or leaks).
- `dns --server` and the system resolver run inside a private mount namespace
  with a `resolv.conf` that lists IPv6 name servers, under ASan, to exercise the
  glibc `nsaddrs` release path (clean).
- Cppcheck 2.13 and clang-tidy 18 (`bugprone-*`, `clang-analyzer-*`,
  `performance-*`).
- Manual CLI probing of edge cases (missing/extra/empty/huge arguments,
  conflicting families, invalid ports, unresolvable hosts).
- `cpack -G DEB` followed by `dpkg-deb -I/-c` and `lintian`.
- The GitHub Actions history of `main`.

## Architecture and execution flow

`main.cpp` forwards arguments to `run_cli` (`cli.cpp`), which validates options
per command, builds a `Target` with libcurl's URL parser (`web.cpp`), runs the
checks, and renders text or schema-1 JSON (`report.cpp`). Checks never print.

| Command | Implementation | Mechanism |
|---|---|---|
| `dns` | `dns.cpp` `lookup_dns` / `parse_dns_response` | glibc `res_nmkquery` + `res_nsend`, bounded `ns_*` decoding |
| `http` | `web.cpp` `http_check` | libcurl, manual redirect loop, body/header caps |
| `tls` | `web.cpp` `tls_check` | libcurl connect-only handshake + `CURLINFO_CERTINFO` |
| `diagnose` | `cli.cpp` `diagnose` | DNS → TCP → TLS → HTTP → conclusion, dependency skips |
| `check` | same as `diagnose` | one-line-per-step text output |
| `tcp` | `web.cpp` `tcp_checks` | libcurl connect-only per port and family |
| `ports` | `system.cpp` `ports_check` | `/proc/net/{tcp,tcp6,udp,udp6}` + `/proc/PID/fd` inode owners |
| `ping` | `system.cpp` `ping_check` | `ping` helper via fork/exec, TCP fallback |
| `trace` | `system.cpp` `trace_check` | `traceroute` helper via fork/exec |

All nine commands named in CLI_SPEC.md are implemented and reachable. Helpers
are executed with `execvp` and an argument vector (no shell), with `--` before
the target, a bounded output buffer (256 KiB), a deadline, and process-group
kill/reap. libcurl, `CURLU`, and resolver state are owned by RAII wrappers.
TLS verification (`VERIFYPEER=1`, `VERIFYHOST=2`) is always on; there is no
bypass option. Proxy environment variables are ignored on purpose.

## Summary of findings

| Severity | Count |
|---|---|
| CRITICAL | 0 |
| HIGH | 3 |
| MEDIUM | 7 |
| LOW | 9 |
| INFORMATIONAL | 8 |

No memory-safety defect, leak, or undefined behaviour was found by sanitizers,
Valgrind, or review. The defects are in result classification, terminal output
safety, CLI edge cases, packaging metadata, and CI.

## Fix status

Commits are on `fix/production-readiness`. "Documented" means the behaviour is
intended for 0.1.0 and is now described in the user documentation.

| Finding | Status | Commit |
|---|---|---|
| H1 tcp unresolvable host reported SKIPPED / exit 3 | Fixed: FAIL with a resolution hint | `097fabb` |
| H2 CI fails on Ubuntu 22.04 (fixture truncation) | Fixed in fixtures; CI rerun pending push | `da79977` |
| H3 terminal escape injection in text output | Fixed: control characters escaped | `7b92aef` |
| M1 `--help` after a target exits 2 | Fixed: help anywhere exits 0 | `170f4f7` |
| M2 HTTPS to HTTP redirect passes silently | Fixed: WARN with `downgrade` detail | `097fabb` |
| M3 DNS failures not machine-readable | Fixed: `error_type` detail, REFUSED named | `df50c3e` |
| M4 `ports` directory iteration can throw mid-scan | Fixed: non-throwing iteration | `c944068` |
| M5 lintian errors in the `.deb` | Fixed: lintian reports no errors or warnings | `7515597` |
| M6 CI lacks packaging, production, sanitizer, `-Werror`, timeouts | Fixed | `e4502ca` |
| M7 empty option values and unreadable `--ca-file` exit 1 | Fixed: exit 2 | `170f4f7` |
| L1 IP literal contradicting `-4`/`-6` | Fixed: exit 2 | `170f4f7` |
| L2 `tls http://…` accepted | Fixed: exit 2 | `170f4f7` |
| L3 empty or stale `address` detail | Fixed | `097fabb` |
| L4 misleading header-limit message | Fixed | `097fabb` |
| L5 empty target accepted | Fixed: exit 2 | `170f4f7` |
| L6 `setenv` between `fork` and `exec` | Fixed: environment built before fork | `c944068` |
| L7 misleading DNS name error | Fixed | `170f4f7` |
| L8 no default build type | Fixed: Release by default | `7515597` |
| L9 static-analysis findings | Fixed or marked as reviewed false positives | `df50c3e`, `170f4f7`, `2150d11` |
| I1 IPv4-only custom resolvers | Documented | — |
| I2 glibc resolver internals | Documented; verified on glibc 2.39 | — |
| I3 OpenSSL backend needed for dates | Documented | — |
| I4 unreachable expired-date branch | No change needed | — |
| I5 no overall `diagnose` deadline | Documented | — |
| I6 documentation drift | Fixed; `docs_consistency` test added | `e28d3c3` |
| I7 no tags or releases | Open: waits for the maintainer's approval | — |
| I8 public internet unverified locally | Open: non-gating CI smoke test | — |

## Findings

### HIGH

**H1 — `tcp` reports an unresolvable host as SKIPPED (exit 3) instead of FAIL.**
`tcp_checks` maps `CURLE_COULDNT_RESOLVE_HOST` to SKIPPED for each family so that
a host without AAAA records is not a failure. When *no* family resolves (for
example `netx tcp nonexistent.invalid`, or `-4` against an IPv6-only host) every
result is SKIPPED, the command exits 3 ("warning"), and scripts treat a dead
name as merely degraded. Reproduced locally (exit 3). Fix: when every attempted
family for a port fails to resolve, report FAIL with a DNS hint.

**H2 — CI on `main` fails on Ubuntu 22.04, and fail-fast hides the other jobs.**
The latest three runs on `main` failed. On Ubuntu 22.04 (libcurl 7.81 with
OpenSSL 3.0) the Python HTTPS fixture answers with HTTP/1.0 and no
`Content-Length`, then closes the TLS socket without `close_notify`; OpenSSL 3
reports "unexpected eof while reading" and `test_tls` / `test_diagnose_dependencies`
fail. Matrix fail-fast then cancels the Release jobs. This is a fixture defect
(real HTTP/1.1 servers delimit bodies), not a netx defect, and netx must not
weaken its TLS truncation checks to hide it. Fix: make fixtures send
HTTP/1.1 with `Content-Length`, set `fail-fast: false`.

**H3 — Terminal control-sequence injection in text output.**
Text reports print remote-controlled strings verbatim: DNS TXT/CAA record data,
HTTP status lines, certificate subject/issuer, and `ping`/`traceroute` output.
A DNS TXT record or certificate field containing ESC sequences can rewrite the
terminal (hide lines, change titles, fake PASS output). JSON output already
escapes control characters correctly. Fix: escape C0/C1 control characters and
invalid UTF-8 in text output (newlines in multi-line helper output are kept and
indented).

### MEDIUM

**M1 — `--help` is rejected after a target or option.** `netx dns example.com --help`
exits 2 ("unknown option"), although CLI_SPEC.md says every command accepts
`--help` and options can precede or follow the target. Only `COMMAND --help` as
the sole argument works.

**M2 — HTTPS → HTTP redirect downgrades pass silently.** `http`, `diagnose` and
`check` follow a redirect from `https://` to `http://` and report PASS, hiding a
deployment problem that exposes the next request in plaintext. Fix: keep
following (the chain is still measured) but report WARN with a `downgrade`
detail and a hint.

**M3 — DNS failure classes are not machine-readable.** NXDOMAIN, SERVFAIL,
REFUSED, timeout, unreachable resolver, malformed answer, and "no records of
this type" are all `FAIL` and are distinguishable only by free-text summaries.
REFUSED is shown as "DNS server returned error 5". Fix: add an `error_type`
detail (additive under schema 1) and name REFUSED.

**M4 — `ports` can abort with exit 2 when a process exits mid-scan.** The scan
uses range-for over `std::filesystem::directory_iterator`, whose `operator++`
throws `filesystem_error` if `readdir` fails (for example when a PID directory
disappears). The exception surfaces as an internal error. Not reproduced in 60
runs while spawning 4,000 short-lived processes, but the code path is real.
Fix: iterate with the non-throwing `increment(error_code)`.

**M5 — Debian package metadata fails lintian.** The generated
`netx-0.1.0-Linux.deb` has `Maintainer: netx contributors` (malformed, no
e-mail), `Section: devel`, an empty extended description, no copyright file,
no changelog, an uncompressed man page, an unstripped binary, and no
`Recommends` for the optional `iputils-ping` / `traceroute` helpers. lintian
reports 6 errors.

**M6 — CI does not cover packaging, production configuration, or sanitizers.**
The workflow builds and tests Debug/Release only. It never builds with
`-DBUILD_TESTING=OFF`, never generates or installs the `.deb`, has no sanitizer
job, does not treat warnings as errors, and has no job timeout.

**M7 — Empty and unusable option values are accepted.** `--server ""` silently
falls back to the system resolver, `--ca-file ""` is ignored, and a
non-existent `--ca-file` is reported as a network check failure (exit 1) rather
than invalid usage (exit 2).

### LOW

**L1 — IP literal and forced family can conflict.** `diagnose 127.0.0.1 -6`
(and `tcp`, `http`, `tls`, `ping`, `trace`) runs and reports a connection
failure instead of rejecting the contradictory request with exit 2.

**L2 — `tls http://host` handshakes against port 80.** An explicit `http://`
URL is accepted by `tls`, producing a confusing handshake failure.

**L3 — Empty and stale `address` details.** Failed connections render
`address: ""`; across redirect hops a previous hop's address can remain when the
final hop fails before connecting.

**L4 — Header-size limit is reported generically.** Exceeding the 64 KiB
response-header cap produces libcurl's "Failed writing header" rather than an
explanation.

**L5 — Empty-string target handling.** `netx http "" example.com` accepts the
second token as the target instead of rejecting the empty argument.

**L6 — `setenv` in the forked child.** `run()` calls `setenv("LC_ALL", ...)`
between `fork` and `exec`, which is not async-signal-safe. Risk is low (the
process is single-threaded at that point) but the environment should be built
before `fork` and passed to `execvpe`.

**L7 — Misleading DNS name error.** Any invalid DNS name (for example a 300
character label) is reported as "expected a DNS hostname or IP address, not a URL".

**L8 — No default build type.** Configuring without `CMAKE_BUILD_TYPE` produces
an unoptimised binary.

**L9 — Static-analysis style issues.** Cppcheck reports two shadowed variables
(`cli.cpp` `ipv4`, `dns.cpp` `address`). clang-tidy reports an `int`
multiplication widened to a pointer offset in SOA parsing (values are bounded,
so not a defect) and a false-positive infinite loop in trace parsing. Cppcheck's
"`body.exceeded` is always false" is a false positive (the libcurl callback sets
it through a pointer).

### INFORMATIONAL

**I1 — IPv4-only custom resolvers.** `--server`/`--compare` accept IPv4 only;
AAAA lookups and IPv6 PTR work, and the system resolver may use IPv6 servers.
Documented limitation for 0.1.0.

**I2 — glibc resolver internals.** `lookup_dns` sets `pfcode` (so SERVFAIL
reaches the parser) and releases `_u._ext.nsaddrs` before narrowing to one
server. Verified on glibc 2.39 under ASan with IPv6 name servers; other libcs
(musl) are not supported.

**I3 — Certificate dates need libcurl's OpenSSL backend.** Other backends yield
WARN ("backend did not expose certificate dates"). Ubuntu's
`libcurl4-openssl-dev` / `libcurl4t64` satisfy this.

**I4 — Unreachable "Certificate has expired" branch.** With verification on,
an expired certificate fails in the handshake (libcurl reports
"certificate has expired") before the date check runs. Behaviour is correct.

**I5 — No overall deadline for `diagnose`.** Each step is bounded separately
(documented in CLI_SPEC.md).

**I6 — Documentation drift.** VALIDATION.md says the workspace has no Git remote
and no CI run; REQUIREMENTS.md targets 22.04 and 24.04 equally and mentions a
"Linux executable" asset rather than the `.deb`; the man page omits most
options; bash completion lacks `--ipv4`, `--ipv6`, `-h`, `-V`; README does not
name `dpkg-dev` (needed by `dpkg-shlibdeps`) for packaging.

**I7 — Release state.** No Git tags and no GitHub Releases exist. README already
warns that the download link needs the release to be published.

**I8 — Public-internet behaviour unverified locally.** `netx diagnose safal.me`
and comparisons with `dig`/`curl`/`openssl s_client` cannot run in this
workspace (no public DNS). CI runners have internet access and are used for a
non-gating smoke test instead.

## Command-by-command verification against CLI_SPEC.md

| Command | Matches spec | Deviations found |
|---|---|---|
| dns | Yes: 9 types, `--server`, `--compare` (≤32), PTR reversal, underscore labels, explicit error kinds | M3, M7, L7 |
| http | Yes: redirects 301/302/303/307/308, loop detection, 0..50 limit, per-response body cap, header cap, proxy ignored, verified TLS | M2, L3, L4 |
| tls | Yes: SNI, hostname/trust verification, dates, 30-day warning, `--chain`, `--ca-file` | L2 |
| diagnose | Yes: order, literal bypass, A→AAAA fallback, dependency skips, not-applicable TLS for HTTP | M2, L1 |
| check | Yes: same checks, short text | — |
| tcp | Partly: per-family results and port validation are correct | H1 |
| ports | Yes: listening TCP / bound UDP, `--established`, `--port`, owner mapping, no root needed | M4 |
| ping | Yes: helper, 1..20 count, loss/jitter, TCP fallback WARN | — |
| trace | Yes: helper, 1..64 hops, SKIPPED for missing/forbidden helper | — |
| all | Exit codes 0/1/2/3 and JSON `exit_code` agree | M1, H3 |

## Plan

1. Fix H1, H3, M1–M4, M7, L1–L7 and L9 in the C++ sources with tests for each.
2. Fix H2 by correcting the fixtures; extend the integration suite to cover every
   command, option, failure path, and to validate every JSON report against
   schema 1.
3. Fix M5, M6 and L8 in CMake, CPack, and the CI workflow (package build,
   install, and removal on Ubuntu 24.04; production build; sanitizers; 22.04 and
   26.04 builds where runners allow).
4. Bring the documentation, man page, and completion in line (I6), and write the
   release checklist and v0.1.0 release notes. Tagging and publishing wait for
   the maintainer's approval.
