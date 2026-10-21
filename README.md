# Nova Shell

Nova Shell is a lightweight, high-performance POSIX-compliant command-line interpreter written in **C++23**. It implements low-level process management, inter-process communication, custom raw-mode terminal line editing, and programmable tab completion, with an emphasis on zero-copy abstractions and minimal heap overhead.

## Table of Contents

- [Core Architecture & Features](#core-architecture--features)
- [Builtin Commands](#builtin-commands)
- [Environment Configuration](#environment-configuration)
  - [History Persistence (`HISTFILE`)](#history-persistence-histfile)
- [Build and Run](#build-and-run)
  - [Linux](#linux-ubuntu-debian-fedora-arch)
  - [macOS](#macos)
  - [Windows](#windows)
- [Performance & Modern C++23 Optimizations](#performance--modern-c23-optimizations)

---

## Core Architecture & Features

| Category | Feature | Implementation Details |
|---|---|---|
| **Input & Parsing** | Raw Terminal Mode | Configures `termios` with `~ICANON` and `~ECHO` to process input character by character. Supports backspace (`127`) and ANSI escape sequences (`\x1b[A`, `\x1b[B`) for history navigation. |
| **Input & Parsing** | Lexical Parser | Handles single quotes (`'...'`), double quotes (`"..."`), backslash escaping (`\`), and parameter expansion (`$VAR`, `${VAR}`), with invalid identifier filtering. |
| **Execution & IPC** | Process Execution | Resolves external binaries through cached `PATH` traversal using `access(..., X_OK)`, then executes them with `fork()`, `execv()`, and `waitpid()`. |
| **Execution & IPC** | Multi-Stage Pipelines | Evaluates pipeline stages recursively from right to left, using `pipe()` and `dup2()` to connect `STDIN_FILENO` and `STDOUT_FILENO` across child processes. |
| **Execution & IPC** | I/O Redirection | Supports standard output and standard error redirection in overwrite (`>`, `1>`, `2>`) and append (`>>`, `1>>`, `2>>`) modes using `dup()` and `dup2()`. |
| **Execution & IPC** | Job Control | Supports asynchronous background execution (`&`), recycles job IDs with `std::set`, and reaps completed processes non-blockingly with `waitpid(..., WNOHANG)`. |
| **Autocompletion** | Static & Dynamic | Completes shell builtins, cached `PATH` binaries, files in relative/current directories, and `~` paths. A single `Tab` completes the longest common prefix (LCP); double `Tab` lists matches. |
| **Autocompletion** | Programmable (`complete`) | Runs external completion generators through IPC pipes and exports `COMP_LINE` and `COMP_POINT` environment variables to collect dynamic suggestions. |

## Builtin Commands

| Command | Supported Flags / Syntax | Description |
|---|---|---|
| `cd` | `cd [dir]`, `cd ~[/dir]` | Changes the current working directory with `chdir()`. Defaults to `HOME` when no argument is provided. |
| `pwd` | `pwd` | Prints the current working directory using `getcwd()` and a stack buffer. |
| `echo` | `echo [args...]` | Writes space-separated arguments to standard output. |
| `type` | `type [cmd...]` | Identifies whether each target is a shell builtin or resolves its executable path through `PATH`. |
| `declare` | `declare [KEY=VAL]`, `declare -p [KEY]` | Defines shell variables after validating identifiers against `[a-zA-Z_][a-zA-Z0-9_]*`, or prints existing variable attributes. |
| `jobs` | `jobs` | Lists active and recently completed background jobs, including state (`Running`/`Done`), PID, and recency markers (`+`/`-`). |
| `complete` | `complete -C <cmd> <target>`, `complete -p`, `complete -r` | Registers an external command generator for tab completion, prints existing completion specifications (`-p`), or removes them (`-r`). |
| `history` | `history [N]`, `history -r <file>`, `history -w <file>`, `history -a <file>` | Displays the last `N` history entries, or reads (`-r`), overwrites (`-w`), or appends (`-a`) history to a file. |
| `exit` | `exit` | Persists session history, restores the original `termios` settings, and terminates the shell. |

---

## Environment Configuration

### History Persistence (`HISTFILE`)

Nova Shell loads command history at startup and saves session history when the shell exits.

- **Custom path:** Set `HISTFILE` before launching Nova Shell to choose a history file.
- **Default fallback:** If `HISTFILE` is unset, Nova Shell uses `history.txt` in the current working directory.

```bash
export HISTFILE="/path/to/custom_history.txt"
./build/nova
```

---

## Build and Run

Nova Shell relies on POSIX system calls such as `fork()`, `execv()`, `pipe()`, `dup2()`, and `termios`. Follow the instructions for your operating system.

### Linux (Ubuntu / Debian / Fedora / Arch)

Install the required build tools and Readline development headers, then configure and build with CMake.

**Ubuntu / Debian**
```bash
sudo apt update
sudo apt install -y build-essential cmake libreadline-dev
```

**Fedora / RHEL**
```bash
sudo dnf install -y gcc-c++ cmake readline-devel
```

**Arch Linux**
```bash
sudo pacman -S --needed base-devel cmake readline
```

**Configure, build, and run**
```bash
cmake -B build
cmake --build build
./build/nova
```

### macOS

Install the Xcode command-line tools and dependencies using Homebrew. If Readline is not available in a standard search path, provide its Homebrew prefix to CMake.

```bash
xcode-select --install
brew install cmake readline

cmake -B build -DCMAKE_PREFIX_PATH="$(brew --prefix readline)"
cmake --build build
./build/nova
```

### Windows

Because Nova Shell uses POSIX system calls, it requires a POSIX compatibility environment on Windows.

#### Option A: Windows Subsystem for Linux (WSL2) — Recommended

Open a WSL2 terminal (for example, Ubuntu), then follow the Linux instructions. On Ubuntu or Debian:

```bash
sudo apt update
sudo apt install -y build-essential cmake libreadline-dev

cmake -B build
cmake --build build
./build/nova
```

#### Option B: MSYS2

Open the **MSYS2 MSYS** shell, which provides POSIX emulation through `msys-2.0.dll`.

```bash
pacman -S --needed base-devel gcc cmake libreadline-devel

cmake -B build -G "Unix Makefiles"
cmake --build build
./build/nova.exe
```

---

## Performance & Modern C++23 Optimizations

Nova Shell is designed to minimize dynamic allocations, avoid redundant system calls, and keep latency along the command execution path low.

- **Zero-copy slicing (`std::string_view` and `std::span`):** Tokenization, path splitting, directory extraction, and pipeline partitioning use views and spans where possible. Pipeline stages (`|`), background-job lists (`&`), and redirections are sliced in place to avoid allocating intermediate vectors or duplicating strings.
- **Allocation-free conversions (`std::to_chars` and `std::from_chars`):** Uses `<charconv>` instead of locale-heavy `std::to_string` and `std::stoi` for tasks such as exporting cursor positions (`COMP_POINT`) and parsing history arguments into stack buffers.
- **Capacity pre-allocation and move semantics:** Vectors and string buffers in performance-sensitive paths—such as parsing, `write_history`, `get_all_possibles`, and `handle_job`—reserve capacity in advance to reduce reallocations. Ownership is transferred with `std::move` and `emplace_back`.
- **Exception-free filesystem traversal:** Passes `std::error_code` to `std::filesystem` operations during directory and `PATH` iteration, avoiding exception overhead when encountering broken symlinks or restricted directories.
- **Algorithmic LCP and branch hints:** Computes the longest common prefix for sorted completion candidates by comparing the first and last entries, in \(O(\min(L))\) time. Uses C++20/23 `[[unlikely]]` attributes on selected null-check guard clauses.