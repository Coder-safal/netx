# netx

C++17 network diagnostics for Linux. The current development version is **0.1.0**.
All nine commands below are implemented. The v0.1.0 release has not been
published yet; see [validation notes](docs/VALIDATION.md) for what has been
verified and the [release checklist](docs/RELEASE_CHECKLIST.md) for what remains.

📖 **[Usage guide](docs/USAGE.md)**: every command, which options each one supports,
sample output, and exit codes. Jump to the
[option support table](docs/USAGE.md#option-support-by-command) or a command:
[dns](docs/USAGE.md#dns) · [http](docs/USAGE.md#http) · [tls](docs/USAGE.md#tls) ·
[diagnose](docs/USAGE.md#diagnose) · [check](docs/USAGE.md#check) · [tcp](docs/USAGE.md#tcp) ·
[ports](docs/USAGE.md#ports) · [ping](docs/USAGE.md#ping) · [trace](docs/USAGE.md#trace)

## Download and install on Ubuntu 24.04 (amd64)

Install the `.deb` package to run `netx` from any directory without compiling it.
The current package targets Ubuntu 24.04 on x86-64/amd64; other distributions,
Ubuntu versions, and architectures need their own builds.

**The download commands below work only after the `v0.1.0` GitHub Release and
its `.deb` asset are published. That has not happened yet:** the repository had
no tags or releases on 2026-12-13. Until then the download returns 404; build the
package locally or install from source as described below.

```sh
sudo apt-get update
sudo apt-get install curl
curl -fLO https://github.com/Coder-safal/netx/releases/download/v0.1.0/netx-0.1.0-Linux.deb
sudo apt-get install ./netx-0.1.0-Linux.deb
```

After installation, run:

```sh
netx --version
netx --help
netx dns safal.me
netx diagnose safal.me
```

For the system ping and route-probing helpers, also install:

```sh
sudo apt-get install iputils-ping traceroute
```

If you built the package yourself (see [Build a Debian package](#build-a-debian-package)),
install it directly from the project directory; no GitHub Release is required:

```sh
sudo apt-get install ./build/packages/netx-0.1.0-Linux.deb
netx diagnose safal.me
```

To update, download a newer compatible `.deb` and install it with the same
`sudo apt-get install ./PACKAGE.deb` form. To uninstall:

```sh
sudo apt-get remove netx
```

### Can I use `sudo apt-get install netx`?

An APT repository or PPA must publish `netx` and be added to your system first.
This project has not configured one yet. A GitHub Release provides a download;
it does not register the package with Ubuntu's repositories. For now, use
`sudo apt-get install ./netx-0.1.0-Linux.deb` after downloading the package.
The `./` tells APT to install a local file and resolve its dependencies.

## Build and test

To compile from source instead, install the build dependencies, clone the
repository, and build. This is checked on Ubuntu 24.04 and, in CI, on 22.04:

```sh
sudo apt-get update
sudo apt-get install git build-essential cmake libcurl4-openssl-dev python3 openssl iputils-ping traceroute
git clone https://github.com/Coder-safal/netx.git
cd netx
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Tests use loopback DNS, HTTP, and TLS servers and do not need internet access.
The test environment must permit local socket creation. Production builds can
use `-DBUILD_TESTING=OFF` to omit Python and test fixtures. If you already have
the source checkout, skip `git clone` and run the CMake commands from its directory.

Without `-DCMAKE_BUILD_TYPE`, single-configuration builds default to `Release`.
Two developer options are available: `-DNETX_WARNINGS_AS_ERRORS=ON` (used by CI)
and `-DNETX_SANITIZE=ON` for AddressSanitizer and UndefinedBehaviorSanitizer,
normally with `-DCMAKE_BUILD_TYPE=Debug`.

## Commands you can run

See the **[usage guide](docs/USAGE.md)** for every command, a table of which
options each command supports, sample output, exit codes, and scripting examples.

```sh
./build/netx --help
./build/netx --version
./build/netx dns safal.me
./build/netx dns safal.me --type MX
./build/netx dns safal.me --type TXT --server 1.1.1.1
./build/netx dns safal.me --compare 1.1.1.1,8.8.8.8
./build/netx dns 1.1.1.1 --type PTR
./build/netx http https://safal.me
./build/netx tls safal.me --chain
./build/netx diagnose safal.me
./build/netx check safal.me
./build/netx tcp safal.me --ports 80,443
./build/netx tcp safal.me --ports 443 -4
./build/netx ports
./build/netx ports --port 443
./build/netx ports --established
./build/netx ping safal.me --count 4
./build/netx trace safal.me --max-hops 16 --timeout 1
./build/netx diagnose safal.me --json
```

The default scheme for a bare hostname is HTTPS. Use `http://HOST:PORT` to check
plaintext HTTP. Bracket IPv6 targets, for example `tcp '[::1]' --ports 443 -6`.
Network failures and missing DNS record types are reported with reasons, not
as usage errors. IPv4 and IPv6 can have different outcomes.

Each command accepts `--json`, and `--help` anywhere after the command. Write an
option and its value as two arguments (`--timeout 5`). Most network commands accept `--timeout 1..30`;
DNS defaults to 2 seconds per resolver attempt, others to 5 seconds per network
step. Ping and trace apply the timeout to each probe. A diagnosis can therefore
last longer than one timeout interval. HTTP's timeout covers the whole redirect
chain. DNS resolvers must be IPv4 addresses, optionally `IP:PORT`.

Exit codes: **0** pass, **1** check failed, **2** invalid usage/internal error,
**3** warning or skipped check. Check `echo $?` immediately after a command.
Plain HTTP diagnosis reports TLS as SKIPPED (not applicable) and still returns 0
when every applicable check passes. Missing IPv6 records
are shown separately by `tcp`; diagnosis passes TCP when either family connects.
Ping uses the system `ping` helper, falling back to TCP when ICMP is unavailable.
Trace uses `traceroute` and reports SKIPPED when it is missing or forbidden.

TLS always verifies hostname and trust. Use `--ca-file PATH` for a private CA;
there is no insecure verification bypass. Certificates expiring within 30 days
warn; invalid/expired certificates fail. An HTTPS URL that redirects to plain
HTTP warns. HTTP(S) checks connect directly and ignore proxy environment
variables, so they measure the target itself. Text output escapes terminal
control characters received from the network.

## Install or update from source

```sh
cmake --install build --prefix "$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"
netx diagnose safal.me
```

Add the PATH export to `~/.bashrc` to keep it in future terminals. Rebuild and
run the install command again after source changes to update your installed copy.
Installation includes a man page and bash completion under the chosen prefix.
To load the completion in the current shell:

```sh
source completions/netx.bash
```

## Build a Debian package

CPack needs `dpkg-shlibdeps` from `dpkg-dev`, and the `file` utility, to work
out the runtime library dependencies. From the project directory, after the
build above:

```sh
sudo apt-get install dpkg-dev file
cpack --config build/CPackConfig.cmake
sudo apt-get install ./build/packages/netx-0.1.0-Linux.deb
```

The package installs `/usr/bin/netx`, the `netx(1)` man page, bash completion,
and the documentation and copyright file under `/usr/share/doc/netx`. It
recommends `ca-certificates`, `iputils-ping`, and `traceroute`. Dependencies are
taken from the build machine, so build the package on the Ubuntu release you
install it on; a package built on 24.04 needs glibc 2.38 or newer.

### Which netx am I running?

If you also installed a user-local build, `~/.local/bin` usually comes before
`/usr/bin` in `PATH`, so the shell keeps running that copy after you install the
package. Check every copy and refresh the shell's command cache:

```sh
type -a netx          # every netx on PATH, in the order the shell tries them
hash -r               # forget the cached location after installing or removing
/usr/bin/netx --version
```

To use only the packaged copy, remove the user-local one with
`rm ~/.local/bin/netx` (and its man page and completion under `~/.local/share`).

## Project documents

- [Usage guide: every command and option](docs/USAGE.md)
- [CLI behavior and options](CLI_SPEC.md)
- [Requirements](REQUIREMENTS.md)
- [Architecture](ARCHITECTURE.md)
- [JSON schema 1](docs/json-schema-1.json)
- [Validation: what was verified and how](docs/VALIDATION.md)
- [Engineering audit for v0.1.0](docs/AUDIT_REPORT.md)
- [v0.1.0 release checklist](docs/RELEASE_CHECKLIST.md)
- [v0.1.0 release notes (draft)](docs/RELEASE_NOTES_v0.1.0.md)

Licensed under the [MIT License](LICENSE).
