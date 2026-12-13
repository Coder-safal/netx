#!/usr/bin/env python3
"""Check that the man page, bash completion, usage guide, and CLI spec match the options the binary accepts."""
from pathlib import Path
import re
import subprocess
import sys

BINARY = str(Path(sys.argv[1]).resolve())
ROOT = Path(__file__).resolve().parent.parent
COMMANDS = ['dns', 'http', 'tls', 'diagnose', 'check', 'tcp', 'ports', 'ping', 'trace']
OPTIONS = ['--json', '--timeout', '-4', '--ipv4', '-6', '--ipv6', '--type', '--server', '--compare',
           '--max-redirects', '--max-body', '--ca-file', '--chain', '--deployment', '--ports', '--port',
           '--established', '--count', '--max-hops']
failures = []


def fail(message):
    failures.append(message)


def accepted(command):
    """Options the binary accepts for a command: anything not rejected as unknown."""
    result = set()
    for option in OPTIONS:
        args = [BINARY, command, option] if command == 'ports' else [BINARY, command, option, 'x.test']
        run = subprocess.run(args, capture_output=True, text=True, timeout=10)
        if f'unknown option for {command}' not in run.stderr:
            result.add(option)
        elif run.returncode != 2:
            fail(f'{command} {option}: unknown option did not exit 2')
    return result


def completion(command):
    script = (f'source {ROOT / "completions/netx.bash"}; COMP_WORDS=(netx {command} x -); COMP_CWORD=3; '
              '_netx_complete; printf "%s\\n" "${COMPREPLY[@]}"')
    run = subprocess.run(['bash', '-c', script], capture_output=True, text=True, timeout=10, check=True)
    return set(run.stdout.split()) - {'--help', '-h'}


def usage_table():
    """Parse the option support table in docs/USAGE.md."""
    text = (ROOT / 'docs/USAGE.md').read_text()
    section = text.split('## Option support by command', 1)[1].split('###', 1)[0]
    rows = [line for line in section.splitlines() if line.startswith('| `')]
    support = {command: set() for command in COMMANDS}
    for row in rows:
        cells = [cell.strip() for cell in row.strip('|').split('|')]
        names = re.findall(r'(--?[a-z0-9-]+)', cells[0])
        for command, cell in zip(COMMANDS, cells[1:]):
            if cell == '✔':
                support[command].update(name for name in names if name in OPTIONS)
    return support


man = (ROOT / 'docs/netx.1').read_text().replace('\\-', '-')
spec = (ROOT / 'CLI_SPEC.md').read_text()
usage = (ROOT / 'docs/USAGE.md').read_text()
help_text = subprocess.run([BINARY, '--help'], capture_output=True, text=True, check=True).stdout
table = usage_table()
for command in COMMANDS:
    binary = accepted(command)
    if completion(command) != binary:
        fail(f'completion for {command}: {sorted(completion(command) ^ binary)} differ from the binary')
    if table[command] != binary:
        fail(f'USAGE.md table for {command}: {sorted(table[command] ^ binary)} differ from the binary')
    for name, text in [('man page', man), ('CLI_SPEC.md', spec), ('--help', help_text)]:
        if not re.search(rf'\b{command}\b', text):
            fail(f'{name} does not mention the {command} command')
for option in OPTIONS:
    for name, text in [('man page', man), ('CLI_SPEC.md', spec), ('USAGE.md', usage)]:
        if option not in text:
            fail(f'{name} does not mention {option}')
version = subprocess.run([BINARY, '--version'], capture_output=True, text=True, check=True).stdout.split()[-1]
if f'netx {version}' not in man:
    fail(f'man page header does not name version {version}')

for message in failures:
    print('FAIL:', message)
print(f'{len(failures)} documentation mismatches')
sys.exit(1 if failures else 0)
