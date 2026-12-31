# PS4 tools

Scripts that set up and use the PS4 tools. The tools themselves are **not** stored in this repository:
the toolchain is about 294 MB (its package tool alone is 78 MB), and a binary committed to git stays in the
history for good. The scripts download pinned versions, check each one against a SHA-256, and keep them in a cache
folder outside the repository (`~/.cache/hoptunes-ps4`, or `$HOPTUNES_PS4_CACHE`).

| File | What it does |
|---|---|
| `fetch-toolchain.sh` | Downloads and unpacks the OpenOrbis PS4 Toolchain v0.5.2 and OpenSSL 1.1. `--orbisweb` also fetches the OrbisWeb v1.10 base package (about 660 MB). |
| `env.sh` | Sets `OO_PS4_TOOLCHAIN`, the OpenSSL 1.1 library path and `DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1`. Source it in a subshell: `(. ps4/tools/env.sh && make)`. |
| `build-test-app.sh` | Builds one of the native test apps (`hello-world`, `graphics`, `diag`) into a `.pkg`. |

## Use
```bash
ps4/tools/fetch-toolchain.sh
ps4/tools/build-test-app.sh diag ./out
```

## You also need
`clang`, `lld`, `make`, `curl`, `tar` and `bzip2` from your system's package manager.

## Pinned files
| File | SHA-256 |
|---|---|
| OpenOrbis PS4 Toolchain `v0.5.2.tar.gz` | `92457ea5cb4b5fe80ca45a578f7899458fec5634143c7091a605cde823941334` |
| OpenSSL 1.1.1w (conda `main` channel) | `dff9c10efc7a4c5d1ba05309cfda77de4453d3681edc432d1f229d96f2dcc7a4` |
| `OrbisWeb-v01.10.pkg` | `43c5e90a4126cc5252e5ac7688aabe5ee9f7a3a64f028f541a49c3e63c029a76` |

## Why OpenSSL 1.1
The toolchain's `PkgTool.Core` is an older .NET program that needs OpenSSL 1.x. Current systems ship OpenSSL 3, so the
script fetches 1.1 into the cache and `env.sh` makes only that tool see it.

## Note on virus scanners
Some scanners flag the toolchain's Go tools (`create-fself`, `create-gp4`, `readoelf`) and `PkgTool.Core`: they patch ELF files and build
console packages, which looks suspicious to a scanner. The scripts only use files that match the checksums above.
