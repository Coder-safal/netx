# netx 0.1.0 release notes (draft)

**Status: draft. v0.1.0 has not been tagged or published.** These notes become
the GitHub Release description once the maintainer approves the release.

netx is a C++17 command-line tool for diagnosing network services on Linux. Each
command reports PASS, WARN, FAIL, or SKIPPED as readable text or as a versioned
JSON document, with stable exit codes for scripts and CI.

## Commands

- `dns`: A, AAAA, CNAME, MX, NS, TXT, SOA, CAA, and PTR records with TTLs, from the
  system resolver, a chosen IPv4 resolver, or several resolvers side by side.
- `http`: status, redirect chain, body size, and DNS, connect, TLS, first-byte,
  and total timings, with redirect, body, header, and time limits.
- `tls`: verified handshake with hostname and trust checks, certificate dates,
  days left, and optionally the chain the server sends.
- `diagnose` and `check`: DNS, TCP, TLS, and HTTP in order, skipping steps whose
  prerequisite failed, with a conclusion.
- `tcp`: IPv4 and IPv6 connection checks per port.
- `ports`: local listening TCP and bound UDP sockets, with owners when visible.
- `ping`: latency, loss, and jitter through the system `ping`, with a TCP
  fallback when ICMP is unavailable.
- `trace`: route probes through the system `traceroute`.

## Behaviour to know

- Exit codes: 0 pass, 1 a check failed, 2 usage or internal error, 3 warnings or
  skipped checks only.
- JSON output follows schema 1 (`docs/json-schema-1.json`); `exit_code` always
  equals the process exit code.
- TLS verification cannot be turned off. Use `--ca-file` for a private CA.
- HTTP checks ignore proxy environment variables and connect directly.
- Text output escapes terminal control characters received from the network.

## Changes since the October 2026 development builds

These fix defects found in the release audit (`docs/AUDIT_REPORT.md`). The JSON
schema is unchanged; one detail key was added.

- `tcp` now FAILs (exit 1) when the host does not resolve in any attempted
  family, instead of reporting SKIPPED (exit 3).
- An `https://` URL that redirects to `http://` now gives WARN (exit 3) with a
  `downgrade` detail, instead of passing silently.
- Failed DNS lookups carry a new `error_type` detail (`nxdomain`, `no_records`,
  `servfail`, `refused`, `server_error`, `timeout`, `unavailable`, `truncated`,
  `malformed`, `internal`), and REFUSED is named instead of "error 5".
- `--help` and `-h` work anywhere after the command and exit 0.
- Empty arguments and option values, `--option=value`, over-long hostnames,
  URLs given to `dns`, `http://` targets for `tls`, IP targets contradicting
  `-4`/`-6`, and unreadable `--ca-file` paths are usage errors (exit 2).
- Text output escapes control characters and invalid UTF-8 from DNS records,
  headers, and helper output.
- `ports` no longer stops if processes exit during the scan; helper processes
  get their environment without calling `setenv` after `fork`.

## Install (Ubuntu 24.04, amd64)

```sh
curl -fLO https://github.com/Coder-safal/netx/releases/download/v0.1.0/netx-0.1.0-Linux.deb
sudo apt-get install ./netx-0.1.0-Linux.deb
netx --version
```

The package depends on `libc6 (>= 2.38)`, `libcurl4t64`, `libgcc-s1`, and
`libstdc++6`, and recommends `ca-certificates`, `iputils-ping`, and
`traceroute`. It is built for Ubuntu 24.04 amd64; on other releases, build from
source (see README). Remove it with `sudo apt-get remove netx`.

## Verification

See `docs/VALIDATION.md` for what was verified and how, including the parts that
were not verified (public internet checks, Ubuntu 22.04 and 26.04 until CI runs).

## Known limitations

- `--server` and `--compare` accept IPv4 resolvers only.
- `diagnose` bounds each step but has no overall deadline.
- Certificate dates need libcurl's OpenSSL backend (Ubuntu's default).
- Linux only; the resolver code relies on glibc.
