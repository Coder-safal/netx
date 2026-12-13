# netx usage guide

This guide covers every netx command: what it checks, which options it accepts, and
how to read its results. Use [CLI_SPEC.md](../CLI_SPEC.md) for the formal
specification.

- [Which command should I use?](#which-command-should-i-use)
- [Requirements](#requirements)
- [How commands are written](#how-commands-are-written)
- [Option support by command](#option-support-by-command)
- Commands: [dns](#dns) · [http](#http) · [tls](#tls) · [diagnose](#diagnose) ·
  [check](#check) · [tcp](#tcp) · [ports](#ports) · [ping](#ping) · [trace](#trace)
- [Reading results](#reading-results)
- [JSON output and scripting](#json-output-and-scripting)
- [Common errors](#common-errors)

## Which command should I use?

| I want to know… | Command | Example |
|---|---|---|
| What a domain resolves to (A, MX, TXT…) | `dns` | `netx dns example.com --type MX` |
| Whether a web page answers, and how fast | `http` | `netx http https://example.com` |
| Whether a certificate is valid and when it expires | `tls` | `netx tls example.com` |
| Whether a site works end to end, with an explanation | `diagnose` | `netx diagnose example.com` |
| The same as `diagnose`, as a short one-line-per-step summary | `check` | `netx check example.com` |
| Whether a port is open over IPv4 and IPv6 | `tcp` | `netx tcp example.com --ports 22,443` |
| Which ports are listening on **this** machine | `ports` | `netx ports` |
| Latency, packet loss, and jitter to a host | `ping` | `netx ping example.com` |
| The network path to a host | `trace` | `netx trace example.com` |

## Requirements

netx runs on **Linux** only. Every command works out of the box except two, which
call standard system tools:

| Command | Needs | If it is missing |
|---|---|---|
| `ping` | `ping` (`sudo apt-get install iputils-ping`) | Falls back to timing TCP connections and reports WARN |
| `trace` | `traceroute` (`sudo apt-get install traceroute`) | Reports SKIPPED |
| `ports` | a readable `/proc` | Reports SKIPPED |

No command requires root. As a normal user, `ports` cannot always see which
program owns a socket. Run it with `sudo` to see every owner.

## How commands are written

```text
netx COMMAND [TARGET] [OPTIONS]
netx --help | -h
netx --version | -V
netx COMMAND --help
```

- Options can go before or after the target: `netx dns --type MX example.com` works.
- Write an option and its value as two arguments: `--timeout 5`, not `--timeout=5`.
- Each option can be given only once. Unknown, repeated, or empty options are
  rejected with exit code 2.
- `--help` or `-h` anywhere after the command prints that command's help and exits 0,
  for example `netx dns example.com --help`. An invalid argument before it is still
  reported with exit code 2.
- Running `netx` with no arguments prints help.

### Targets

| Target form | Meaning | Example |
|---|---|---|
| `host` | HTTPS on port 443 | `netx tls example.com` |
| `host:port` | HTTPS on that port | `netx tls example.com:8443` |
| `http://host[:port]/path` | Plain HTTP (port 80 by default) | `netx http http://example.com` |
| `https://host[:port]/path` | HTTPS | `netx http https://example.com/health` |
| `1.2.3.4` | IPv4 address | `netx tcp 192.0.2.10 --ports 22` |
| `[::1]` | IPv6 address; the brackets are required | `netx tcp '[::1]' --ports 443 -6` |

`dns` is different: it takes a plain DNS name or IP address, never a URL, and IPv6
addresses are written without brackets.

Hostnames must have labels of 1 to 63 characters and at most 253 characters in
total. `tls` needs an HTTPS target: `host`, `host:port`, or an `https://` URL. An IP
address target cannot be combined with the other family's flag, so
`netx tcp 192.0.2.10 -6` is a usage error.

Only `http://` and `https://` URLs are accepted, and URLs containing a username or
password are rejected. HTTP checks connect directly and ignore `http_proxy` /
`https_proxy`, so they measure the target itself, not your proxy.

## Option support by command

✔ = supported. Using an option that a command does not support is an error (exit 2).

| Option | dns | http | tls | diagnose | check | tcp | ports | ping | trace |
|---|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|
| `--json` | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ |
| `--help`, `-h` | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ |
| `--timeout SECONDS` | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | | ✔ | ✔ |
| `-4` / `--ipv4`, `-6` / `--ipv6` | | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ | ✔ |
| `--type TYPE` | ✔ | | | | | | | | |
| `--server IPV4[:PORT]` | ✔ | | | | | | | | |
| `--compare IPV4,IPV4,…` | ✔ | | | | | | | | |
| `--max-redirects N` | | ✔ | | ✔ | ✔ | | | | |
| `--max-body BYTES` | | ✔ | | ✔ | ✔ | | | | |
| `--ca-file PATH` (must be a readable file) | | ✔ | ✔ | ✔ | ✔ | | | | |
| `--chain` | | | ✔ | ✔ | ✔ | | | | |
| `--deployment` | | | | ✔ | ✔ | | | | |
| `--ports P1,P2,…` | | | | | | ✔ | | | |
| `--port N` | | | | | | | ✔ | ✔ | |
| `--established` | | | | | | | ✔ | | |
| `--count N` | | | | | | | | ✔ | |
| `--max-hops N` | | | | | | | | | ✔ |

### Option values and defaults

| Option | Allowed values | Default |
|---|---|---|
| `--timeout` | 1–30 seconds | 2 for `dns`; 5 for everything else |
| `--type` | `A` `AAAA` `CNAME` `MX` `NS` `TXT` `SOA` `CAA` `PTR` | `A` |
| `--server` | IPv4 address, optional `:PORT` (1–65535) | system resolver |
| `--compare` | up to 32 comma-separated IPv4 resolvers | — |
| `--max-redirects` | 0–50 | 10 |
| `--max-body` | 1–104857600 bytes (100 MiB), per response | 1048576 (1 MiB) |
| `--ports` | up to 32 comma-separated ports, 1–65535 | the target's port |
| `--port` | 1–65535 | all ports (`ports`); target's port (`ping`) |
| `--count` | 1–20 | 4 |
| `--max-hops` | 1–64 | 16 |

`-4` and `-6` cannot be used together. `--server` and `--compare` cannot be used
together.

**What `--timeout` covers:**
- `dns`: each resolver attempt.
- `http`: the whole redirect chain.
- `tcp`: each connection.
- `ping` and `trace`: each probe or hop.
- `diagnose` and `check`: each step separately, so the whole run can take longer
  than one timeout.

---

## dns

Looks up DNS records and shows each record's data, TTL, and how long the lookup took.

```text
netx dns NAME [--type TYPE] [--server IPV4[:PORT] | --compare IPV4,IPV4,…] [--timeout S] [--json]
```

```sh
netx dns example.com                         # A records
netx dns example.com --type AAAA             # IPv6 addresses
netx dns example.com --type MX               # mail servers
netx dns _dmarc.example.com --type TXT       # DMARC policy (underscore names are allowed)
netx dns example.com --type CAA              # which CAs may issue certificates
netx dns 1.1.1.1 --type PTR                  # reverse lookup (IPv4 or IPv6 address)
netx dns example.com --server 1.1.1.1        # ask a specific resolver
netx dns example.com --server 127.0.0.1:5353 # resolver on a custom port
netx dns example.com --compare 1.1.1.1,8.8.8.8,9.9.9.9  # one result per resolver
```

```text
$ netx dns example.com
PASS DNS: example.com (A)
  record_1: 172.66.147.243  TTL 4s
  record_2: 104.20.23.154  TTL 4s
  server: system
  Lookup time: 0.23 ms
```

**Results**
- **PASS**: at least one record of the requested type was returned.
- **FAIL**: the reason is spelled out in the summary, and the `error_type` detail
  names it for scripts:

  | `error_type` | Meaning |
  |---|---|
  | `nxdomain` | The domain does not exist |
  | `no_records` | The name exists but has no record of the requested type |
  | `servfail` | The resolver failed to answer |
  | `refused` | The resolver refused the query |
  | `server_error` | Another resolver error code |
  | `timeout` | No answer before `--timeout` |
  | `unavailable` | No resolver could be reached |
  | `truncated` | The answer did not fit and could not be retried |
  | `malformed` | The response was invalid |
  | `internal` | netx could not build or send the query |
- In text mode, a failed DNS lookup is printed to **stderr**. With `--json` it
  goes to stdout like every other result.

**Good to know**
- `--server` and `--compare` accept IPv4 resolvers only. The system resolver may
  use IPv6 servers from `/etc/resolv.conf`.
- `--compare` is useful after a DNS change, to see which resolvers still serve old
  data. netx does not decide which answer is correct and does not perform DNSSEC
  validation.
- Internationalised domain names must be written in punycode (`xn--…`).
- A null MX (a domain that accepts no mail) is shown as `0 .`.

## http

Sends a GET request and reports the status code, the redirects followed, the body
size, and a timing breakdown. The response body is discarded, never printed.

```text
netx http URL [--max-redirects N] [--max-body BYTES] [--ca-file PATH] [-4|-6] [--timeout S] [--json]
```

```sh
netx http https://example.com
netx http example.com                        # a bare host means https://
netx http http://example.com:8080/health     # plain HTTP on a custom port
netx http https://example.com --max-redirects 0   # fail on any redirect
netx http https://internal.lan --ca-file ./company-ca.pem
netx http https://example.com -6             # force IPv6
```

```text
$ netx http https://example.com
PASS HTTP: HTTP 200 from https://example.com/
  address: 2606:4700:10::ac42:93f3
  body_bytes: 577
  connect: 10.453 ms
  dns: 100.478 ms
  first_byte: 142.880 ms
  redirect_chain: HTTP/2 200
  status: 200
  tls: 19.087 ms
  total: 143.016 ms
  Elapsed time: 143.02 ms
```

**Results**
- **PASS**: the final response is below 400.
- **WARN**: an `https://` request was redirected to a plain `http://` URL and the
  final response is below 400. The `downgrade` detail shows the hop.
- **FAIL**:
  - the status is 400 or higher;
  - a redirect loops, or there are more redirects than `--max-redirects`;
  - a redirect points to a non-HTTP scheme or to a URL with a username or password;
  - a response body is larger than `--max-body`, or its headers exceed 64 KiB;
  - TLS verification fails, the connection fails, or the request times out.

**Good to know**
- Redirects with status 301, 302, 303, 307, and 308 are followed, but only to
  `http`/`https` URLs. A 3xx response without a `Location` header is the final
  response.
- `dns`, `connect`, `tls`, and `first_byte` describe the last request in the
  chain. `total` covers the whole chain.
- Certificates are always verified. There is no option to skip verification; use
  `--ca-file` for a private CA.

## tls

Performs a verified TLS handshake and reports the certificate's subject, issuer,
validity dates, and days remaining. No HTTP request is sent.

```text
netx tls HOST[:PORT] [--chain] [--ca-file PATH] [-4|-6] [--timeout S] [--json]
```

```sh
netx tls example.com
netx tls example.com:8443
netx tls example.com --chain                 # also show every certificate the server sends
netx tls 10.0.0.5:443 --ca-file ./ca.pem     # private CA
```

```text
$ netx tls example.com
PASS TLS: Verified TLS handshake with example.com:443
  Expire date: Dec 25 22:56:35 2026 GMT
  Issuer: C = US, O = SSL Corporation, CN = Cloudflare TLS Issuing ECC CA 3
  Start date: Sep 26 22:49:11 2026 GMT
  Subject: CN = example.com
  days_left: 41
  hostname_match: PASS
  trust_chain: PASS
  ...
```

**Results**
- **PASS**: trusted, matches the hostname, and expires in more than 30 days.
- **WARN**: expires within 30 days, or the TLS library could not provide the
  certificate dates.
- **FAIL**: untrusted, wrong hostname, expired, not yet valid, or the handshake
  failed.

`--chain` shows the certificates the server actually sends. Servers usually leave
out the root certificate.

## diagnose

Runs a full deployment check in order: **DNS → TCP → TLS → HTTP → CONCLUSION**.
If a step fails, the steps that depend on it are marked SKIPPED, so the first
FAIL points at the actual problem.

```text
netx diagnose HOST_OR_URL [--chain] [--ca-file PATH] [--max-redirects N] [--max-body BYTES]
                          [--deployment] [-4|-6] [--timeout S] [--json]
```

```sh
netx diagnose example.com
netx diagnose https://example.com/health
netx diagnose http://example.com             # TLS is skipped as not applicable
netx diagnose example.com -4                 # IPv4 only
```

**How each step works**
1. **DNS**: looks up A records, falling back to AAAA if there are none. With `-6`
   it looks up AAAA. An IP-address target skips the lookup. If both lookups fail,
   both errors are shown.
2. **TCP**: tries IPv4 and IPv6 and passes if either one connects. Each address
   family's result is listed in the details.
3. **TLS**: a verified handshake for `https://` targets. For `http://` targets it
   is SKIPPED as not applicable, and that **does not** change the exit code.
4. **HTTP**: a request with the same rules as `netx http`.
5. **CONCLUSION**: a one-line verdict.

`--deployment` is accepted for clarity but changes nothing. `diagnose` always runs
the full deployment check.

## check

Runs exactly the same checks as `diagnose` and returns the same exit code, but the
text output is one line per step. Use it in deploy scripts and CI logs. With
`--json`, its output is identical to `diagnose`.

```sh
netx check example.com
netx check https://staging.example.com --ca-file ./ca.pem
```

```text
$ netx check example.com
PASS DNS: example.com (A)
PASS TCP: Target port is reachable
PASS TLS: Verified TLS handshake with example.com:443
PASS HTTP: HTTP 200 from https://example.com/
PASS CONCLUSION: DNS, connectivity, certificate, and HTTP checks passed.
```

## tcp

Tests whether TCP connections succeed, separately for IPv4 and IPv6, on one or
more ports.

```text
netx tcp HOST [--ports P1,P2,…] [-4|-6] [--timeout S] [--json]
```

```sh
netx tcp example.com                         # port 443
netx tcp example.com --ports 22,80,443       # several ports
netx tcp db.internal --ports 5432 -4         # IPv4 only
netx tcp '[2001:db8::10]' --ports 443 -6
```

Each port produces a `TCP/IPv4` and a `TCP/IPv6` result:
- **PASS**: connected.
- **SKIPPED**: the host has no address in that family, for example no AAAA record,
  while the other family has one.
- **FAIL**: connection refused, timed out, or unreachable. When the name has no
  address in any family that was tried, each result FAILs with `Could not resolve
  HOST` (or `No IPv4 address for HOST` with `-4`), so a typo cannot look like a warning.

## ports

Lists sockets on **the local machine**: listening TCP ports and bound UDP ports,
with the program that owns each one when it can be determined. It takes no target.

```text
netx ports [--port N] [--established] [-4|-6] [--json]
```

```sh
netx ports                       # everything listening
netx ports --port 5432           # is anything listening on 5432?
netx ports --established         # current TCP connections instead of listeners
netx ports -6                    # IPv6 sockets only
sudo netx ports                  # show owners of every socket
```

```text
$ netx ports --port 22
PASS PORTS: 2 matching sockets
  1: tcp 0.0.0.0:22 -> 0.0.0.0:0 LISTEN unknown (owner hidden; run as root to see all owners)
  2: tcp6 [::]:22 -> [::]:0 LISTEN unknown (owner hidden; run as root to see all owners)
```

Each row reads: protocol, local address, remote address, state (`LISTEN`, `BOUND`,
or `ESTABLISHED`), and owner. Finding no matching sockets is still a PASS; the
summary reads `0 matching sockets`.

## ping

Measures latency, packet loss, and jitter with ICMP using the system `ping`.

```text
netx ping HOST [--count N] [--port N] [-4|-6] [--timeout S] [--json]
```

```sh
netx ping example.com
netx ping example.com --count 10
netx ping example.com -6
netx ping example.com --port 22    # port used only if ICMP is unavailable
```

Details include `latency_min_ms`, `latency_mean_ms`, `latency_max_ms`,
`jitter_stddev_ms`, `packet_loss`, and the raw `ping` output.

- **PASS**: all replies received.
- **WARN**: some packets lost.
- **FAIL**: no replies, `ping` failed, or the run exceeded its overall deadline.
  With TCP fallback, FAIL means no TCP connection succeeded.

**TCP fallback:** if `ping` is not installed or ICMP is not permitted, netx times
TCP connections to the target port instead (443 by default, or `--port`). It
reports **WARN** because a TCP connection time is not the same as an ICMP round
trip. `method` in the details tells you which approach was used.

## trace

Shows the route to a host using the system `traceroute`, with one probe per hop.

```text
netx trace HOST [--max-hops N] [-4|-6] [--timeout S] [--json]
```

```sh
netx trace example.com
netx trace example.com --max-hops 30 --timeout 1   # faster on paths that filter probes
```

- **PASS**: the destination was reached and every hop answered.
- **WARN**: the destination was not reached within `--max-hops`, or some hops did
  not answer (`*`). Many routers drop probes, so WARN is common and does not mean
  the host is down.
- **FAIL**: `traceroute` failed, or the run exceeded its overall deadline.
- **SKIPPED**: `traceroute` is not installed or is not permitted.

The full hop list is in the `hops` detail.

---

## Reading results

Every check prints one line in the form `STATUS CHECK: summary`, followed by
details and sometimes `Hint:` lines that suggest what to check next.

Text output never passes terminal control characters through. Data from the
network, such as a TXT record, shows them as escapes like `\x1b`, and invalid UTF-8
appears as `�`. JSON output keeps the exact text, encoded by JSON's own escaping.

| Status | Meaning |
|---|---|
| `PASS` | The check succeeded |
| `WARN` | It works, but something needs attention (expiring certificate, packet loss…) |
| `FAIL` | The check failed. Read the summary and the hints |
| `SKIPPED` | Not run, because a prerequisite failed, a helper tool is missing, or it does not apply |

### Exit codes

| Code | Meaning |
|---|---|
| `0` | Everything passed. Not-applicable steps, such as TLS for an `http://` URL, do not count |
| `1` | At least one check failed |
| `2` | Invalid command or option, or an internal error. The message is on stderr |
| `3` | No failures, but at least one WARN or SKIPPED |

Check the exit code with `echo $?` right after a command.

## JSON output and scripting

Add `--json` to any command for machine-readable output on stdout. The format is
[JSON schema 1](json-schema-1.json):

```json
{"schema_version":1,"exit_code":0,"results":[
  {"check":"HTTP","status":"PASS","summary":"HTTP 200 from https://example.com/",
   "elapsed_ms":143.016,"details":{"status":"200","total":"143.016 ms", "...": "..."},
   "hints":[]}
]}
```

- `exit_code` always matches the process exit code.
- Every value in `details` is a string, with units included where they apply
  (`"143.016 ms"`).
- Numbered keys appear in numeric order (`record_2` before `record_10`).
- Text is valid UTF-8.

**Examples**

```sh
# Fail a deployment if the site is not fully healthy
netx check https://example.com || { echo "deploy check failed"; exit 1; }

# Treat warnings as failures as well
netx check https://example.com; [ $? -eq 0 ] || exit 1

# Days until the certificate expires
netx tls example.com --json | jq -r '.results[0].details.days_left'

# HTTP status code
netx http https://example.com --json | jq -r '.results[0].details.status'

# Every A record
netx dns example.com --json | jq -r '.results[0].details | to_entries[] | select(.key | startswith("record_")) | .value'

# Print the first failing step of a diagnosis
netx diagnose example.com --json | jq -r '.results[] | select(.status=="FAIL") | "\(.check): \(.summary)"' | head -1
```

## Common errors

These are usage errors. They exit with code 2 and print to stderr.

| Message | Cause and fix |
|---|---|
| `missing target, for example: netx dns safal.me` | The command needs a host or URL |
| `ports takes no target` | `ports` only inspects the local machine. Use `--port N` to filter |
| `unknown option for COMMAND: X` | That command does not support the option. See the [support table](#option-support-by-command) |
| `repeated option: X` | Each option can be given only once |
| `missing value for X` | The option needs a value, e.g. `--timeout 5` |
| `empty value for X` / `empty argument` | An empty string such as `--timeout ""` was given |
| `write --X VALUE as two arguments, not --X=VALUE` | Use `--timeout 5`, not `--timeout=5` |
| `expected one target` | Only one host or URL is allowed |
| `unsupported --type; use A, AAAA, …` | Use one of the listed record types |
| `invalid DNS name: …` | `dns` names use letters, digits, hyphens, and underscores, labels of 1–63 characters, 253 characters in total |
| `invalid hostname: labels must be 1 to 63 characters…` | The host part of the target is too long |
| `tls expects HOST[:PORT] or an https:// URL, not an http:// URL` | Plain HTTP has no TLS. Use `netx http` |
| `the target is an IPv4 address, which conflicts with -6` | Drop `-6`, or use an IPv6 target |
| `cannot read --ca-file PATH` | The file does not exist, is not a regular file, or is not readable |
| `--timeout must be an integer from 1 to 30` | Values are whole numbers without units: `5`, not `5s` |
| `expected a DNS hostname or IP address, not a URL` | `dns` takes `example.com`, not `https://example.com` |
| `--server requires an IPv4 address…` | Use an IPv4 address such as `1.1.1.1` or `1.1.1.1:53` |
| `choose --server or --compare` | Use only one of them |
| `choose either IPv4 or IPv6` | `-4` and `-6` cannot be used together |
| `invalid hostname or URL; bracket IPv6 addresses` | Write IPv6 addresses as `[::1]` or `[::1]:8443` |
| `only HTTP and HTTPS URLs are supported` | Other schemes, such as `ftp://`, are rejected |
| `URLs containing credentials are not supported` | Remove `user:pass@` from the URL |

Network problems such as an unreachable host, a refused connection, or a bad
certificate are not usage errors. They are reported as a FAIL with a reason and
hints, and exit with code 1.
