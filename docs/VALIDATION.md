# Validation — 2026-12-13

This records what was checked for v0.1.0 on branch `fix/production-readiness`,
and how. Each item is marked:

- **VERIFIED**: run and observed in this environment.
- **NOT VERIFIED**: not run; the reason is given.
- **BLOCKED**: could not run here; the reason and the way to run it are given.
- **PENDING**: set up, waiting on a later step (usually CI after the push).

Earlier manual comparisons from 2026-10-27 are kept at the end for reference.

## Environment

Ubuntu 24.04.5 LTS container, x86-64, GCC 13.3, CMake 3.28, libcurl 8.5.0
(OpenSSL backend), glibc 2.39, Python 3, cppcheck 2.13, clang-tidy 18,
Valgrind, lintian. Running as root. No public internet: the system resolver
answers NXDOMAIN for every public name. No IPv6 in the kernel (`AF_INET6` is not
supported), so IPv6 fixtures skip here.

## Build

| Check | Result |
|---|---|
| Fresh clone, `cmake -S . -B build` defaults to Release | VERIFIED |
| Release build, `-Wall -Wextra -Wpedantic -Werror`, every target | VERIFIED: 0 warnings |
| Debug build, warnings as errors | VERIFIED: 0 warnings |
| Production build, `-DBUILD_TESTING=OFF`, no test binaries built | VERIFIED |
| AddressSanitizer + UBSan Debug build | VERIFIED: 0 warnings |

## Tests

`ctest --test-dir build --output-on-failure` runs six entries: `cli_unit`,
`dns_unit`, `offline_integration`, `docs_consistency`, `cli_version`, `cli_help`.

| Configuration | Result |
|---|---|
| Release | VERIFIED: 6 of 6 passed |
| Debug | VERIFIED: 6 of 6 passed |
| ASan + UBSan (leak detection on, abort on error) | VERIFIED: 6 of 6 passed |

Inside those entries:

- `cli_unit`: 57 assertion sites, including about 60 invalid-input cases that must
  exit 2 with empty stdout, help after the target for every command, DNS
  `error_type` rendering, hostile TXT escaping in text and JSON, and exit-code
  aggregation. VERIFIED: passed.
- `dns_unit`: 40 assertion sites over hand-built DNS packets: every record type,
  compressed names, CNAME chains, truncated and overrunning records, every packet
  prefix (no crash), and every `error_type`. VERIFIED: passed.
- `offline_integration`: 22 test groups against loopback DNS, HTTP/1.1, HTTPS
  (valid, soon-expiring, wrong-host, expired, and not-yet-valid certificates)
  and controlled `ping`/`traceroute` helpers. Every JSON report is checked
  against schema 1. VERIFIED: 20 passed, 2 skipped, 0 failed. The two skips are
  `test_ipv6_http_and_tls` and `test_tcp_ipv6`, because this kernel has no
  IPv6. The suite also passed on GitHub-hosted Ubuntu 22.04 and 24.04 runners
  (CI run below), where IPv6 loopback is available.
- `docs_consistency`: for each command, the options the binary accepts equal the
  bash completion and the usage-guide table, and every option and command
  appears in the man page and CLI spec. VERIFIED: 0 mismatches. A deliberate
  mismatch was confirmed to fail it.

No test was removed or weakened. One test expectation was corrected: DNS text
failures go to stderr, as CLI_SPEC.md specifies.

## Runtime and static analysis

| Check | Result |
|---|---|
| Valgrind (memcheck, full leak check) on `http`, `diagnose --json`, `tcp` (open, refused, unresolvable), `ports`, `ping`, `trace`, `dns` (unreachable resolver), `tls` (plain port), a usage error | VERIFIED: no errors, no leaks |
| JSON output of every command validated with Python `jsonschema` against `docs/json-schema-1.json`, and `exit_code` equal to the process exit | VERIFIED |
| cppcheck 2.13 with the compilation database (`warning,style,performance,portability`) | VERIFIED: 0 findings after reviewed suppressions (`useStlAlgorithm`, `constVariableReference`, and two inline-marked false positives) |
| clang-tidy 18 (`bugprone-*`, `performance-*`, `clang-analyzer-*`) | VERIFIED: remaining notes reviewed; none is a defect (string concatenation style, vector reservation, bounded `unsigned char` to `char` copy) |
| Resolver with IPv6 and link-local name servers in `/etc/resolv.conf`, under ASan | VERIFIED: no memory errors |
| `ports` while 4000 short-lived processes start and exit | VERIFIED: no failure in 60 runs |

## Debian package

Built from a fresh clone with the production configuration and
`cpack --config build-production/CPackConfig.cmake`.

| Check | Result |
|---|---|
| File name `netx-0.1.0-Linux.deb` | VERIFIED |
| Metadata: Package netx, Version 0.1.0, Architecture amd64, Section net, Maintainer, Homepage, extended description | VERIFIED |
| Depends: `libc6 (>= 2.38), libcurl4t64 (>= 7.63.0), libgcc-s1 (>= 3.0), libstdc++6 (>= 13.1)`; Recommends: `ca-certificates, iputils-ping, traceroute` | VERIFIED |
| Contents: stripped `/usr/bin/netx`, `/usr/share/man/man1/netx.1.gz`, bash completion, `/usr/share/doc/netx/{copyright,changelog.gz,README.md,CLI_SPEC.md,json-schema-1.json}` | VERIFIED |
| `lintian` | VERIFIED: no errors or warnings; two informational tags (`.comment` section, no fortified functions) |
| `sudo apt-get install ./build/packages/netx-0.1.0-Linux.deb` | VERIFIED (as root, without `sudo`) |
| `command -v netx` is `/usr/bin/netx`; `netx --version` prints `netx 0.1.0`; `netx --help` | VERIFIED |
| Man page renders with `man --warnings` and no warnings | VERIFIED from the package contents. This container's dpkg excludes `/usr/share/man`, so CI checks it after installation instead: on Ubuntu 22.04 and 24.04 the installed package lists the man page and its `.TH` header reads correctly (VERIFIED in CI). `man --warnings` on an installed system is NOT VERIFIED |
| Bash completion completes commands and per-command options | VERIFIED |
| `sudo apt-get remove netx` removes the binary, completion, and docs | VERIFIED |
| A user-local copy in `~/.local/bin` shadows `/usr/bin/netx` until removed; `type -a netx` and `hash -r` show and fix it | VERIFIED; documented in README |
| `netx diagnose safal.me` | BLOCKED here (no public DNS). VERIFIED from the installed package in CI on Ubuntu 22.04 and 24.04 (2026-12-14): DNS, TCP, TLS, and HTTP all PASS. On 22.04 the runner resolved an IPv6 address but had no IPv6 route, so TCP/IPv6 reported FAIL while TCP/IPv4 passed and the TCP check passed overall; on 24.04 TCP/IPv6 was SKIPPED (no IPv6 address) |

SHA-256 of the package built here (local build, not a release artifact):
`817314cc835bbe37d9c21af7c0d1dc5af134ccf414dc1370e0a6183fe8fd9bba`.
The release asset must be built by CI or rebuilt and re-hashed at release time.

## Ubuntu compatibility

| Release | Status |
|---|---|
| Ubuntu 24.04 amd64 | VERIFIED here and in CI: build, tests (Debug and Release), sanitizers, package, lintian, install, run, remove |
| Ubuntu 22.04 amd64 | VERIFIED in CI: build and tests (Debug and Release), package, lintian, install, run, remove. The 22.04 failure on `main` (`13952fb`), caused by HTTP/1.0 fixture bodies ended by a TLS close without close_notify, is fixed by `da79977` |
| Ubuntu 26.04 | VERIFIED in CI only, in the non-gating `ubuntu:26.04` container job (GCC 15.2, CMake 4.2): build with warnings as errors, all 6 tests, package, install, run, and remove. The first two runs failed in CI setup, not in netx: the container lacked the `file` utility that CPack needs (fixed in `8bd99be`), and dash's command cache hid the removal (fixed in `59404e6`). Not tested on a full 26.04 install; the release targets 24.04 |
| Other distributions, architectures | NOT VERIFIED; the `.deb` targets Ubuntu 24.04 amd64 only |

## Continuous integration

| Check | Status |
|---|---|
| Workflow parses as YAML; package-job shell steps run locally under `bash -e` | VERIFIED |
| GitHub Actions run of the updated workflow | VERIFIED: [run 49201961953](https://github.com/Coder-safal/netx/actions/runs/49201961953) on `59404e6` (2026-12-14). All 10 jobs passed: Build and test on 22.04 and 24.04 in Debug and Release, AddressSanitizer and UBSan, cppcheck, Production build, Debian package on 22.04 and 24.04, and the informational `ubuntu:26.04` container job. The first run ([49201454859](https://github.com/Coder-safal/netx/actions/runs/49201454859), on `6363983`) passed every gating job |

## Public internet and manual comparisons

BLOCKED in this environment (no public DNS). The installed package ran
`netx diagnose safal.me` successfully in CI on 2026-12-14 (see Debian
package). The side-by-side comparisons with `dig`, `curl`, and `openssl`
recorded on 2026-10-27 below were made before the fixes on this branch and are
kept for reference; they should be repeated before release (see the release
checklist).

### 2026-10-27 comparisons (previous environment)

- `netx dns safal.me` and `dig safal.me A +noall +answer` returned `76.76.21.21`.
- `netx http https://safal.me` and `curl` both returned HTTP 200 with comparable
  timing phases.
- `netx tls safal.me` and `openssl s_client` both verified the hostname and
  chain; the leaf was issued by Let's Encrypt YR2.
- `netx diagnose safal.me` passed all four applicable checks.
- Real ICMP ping and traceroute to 127.0.0.1 succeeded.

## Not claimed

No GitHub Release, tag, APT repository, or PPA exists. No external review has
been done. Ubuntu 26.04 is checked only in a CI container, not on a full install.
