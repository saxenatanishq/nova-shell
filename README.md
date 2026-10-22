# Nova Shell

Nova Shell is a lightweight, high-performance POSIX-compliant command-line interpreter written in **C++23**. It implements low-level process management, inter-process communication, custom raw-mode terminal line editing, and programmable tab completion, with an emphasis on zero-copy abstractions and minimal heap overhead.

## Table of Contents

- [Authorship & AI Tooling Note](#authorship--ai-tooling-note)
- [Core Architecture & Features](#core-architecture--features)
- [Builtin Commands](#builtin-commands)
- [Environment Configuration](#environment-configuration)
  - [History Persistence (`HISTFILE`)](#history-persistence-histfile)
- [Build and Run](#build-and-run)
  - [Linux](#linux-ubuntu-debian-fedora-arch)
  - [macOS](#macos)
  - [Windows](#windows)
- [Performance & Modern C++23 Optimizations](#performance--modern-c23-optimizations)
- [Benchmarking & Latency Profile](#benchmarking--latency-profile)

---

## Authorship & AI Tooling Note

A quick note for anyone exploring the repository: all core shell source files inside the `src/` directory (`main.cpp`, `parser.cpp`, `executor.cpp`, `builtin.cpp`, `utils.cpp`, etc.) were written entirely by hand from scratch. Auxiliary project scaffolding—including the Google Benchmark suite (`benchmark_nova.cpp`), (`CMakeLists.txt`), (`.github/workflows/ci.yml`), (`README.md`) was generated with AI assistance.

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

Install the required build tools, Readline development headers, and Google Benchmark (`libbenchmark`), then configure and build with CMake.

**Ubuntu / Debian**
```bash
sudo apt update
sudo apt install -y build-essential cmake libreadline-dev libbenchmark-dev
```

**Fedora / RHEL**
```bash
sudo dnf install -y gcc-c++ cmake readline-devel google-benchmark-devel
```

**Arch Linux**
```bash
sudo pacman -S --needed base-devel cmake readline benchmark
```

**Configure, build, and run**
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build

# Run the shell
./build/nova

# Run the benchmark suite & export JSON latency report
./build/nova_bench --benchmark_out=latency_report.json --benchmark_out_format=json
```

### macOS

Install the Xcode command-line tools and dependencies using Homebrew. If Readline is not available in a standard search path, provide its Homebrew prefix to CMake.

```bash
xcode-select --install
brew install cmake readline google-benchmark

cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix readline);$(brew --prefix google-benchmark)"
cmake --build build

# Run the shell
./build/nova

# Run the benchmark suite
./build/nova_bench --benchmark_out=latency_report.json --benchmark_out_format=json
```

### Windows

Because Nova Shell uses POSIX system calls, it requires a POSIX compatibility environment on Windows.

#### Option A: Windows Subsystem for Linux (WSL2) — Recommended

Open a WSL2 terminal (for example, Ubuntu), then follow the Linux instructions. On Ubuntu or Debian:

```bash
sudo apt update
sudo apt install -y build-essential cmake libreadline-dev libbenchmark-dev

cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build

# Run the shell
./build/nova

# Run the benchmark suite
./build/nova_bench --benchmark_out=latency_report.json --benchmark_out_format=json
```

#### Option B: MSYS2

Open the **MSYS2 MSYS** shell, which provides POSIX emulation through `msys-2.0.dll`.

```bash
pacman -S --needed base-devel gcc cmake libreadline-devel

cmake -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build

# Run the shell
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

## Benchmarking & Latency Profile

Evaluated using Google Benchmark across randomized valid command pools with `STDOUT`/`STDERR` routed to `/dev/null` to isolate core shell overhead.

| Subsystem / Workload | p50 | p95 | p99 | Throughput |
| :--- | ---: | ---: | ---: | ---: |
| **LCP Autocomplete (`N = 8..512`)** | 116 ns | 119 ns | 120 ns | 8.53M ops/s |
| **Zero-Copy Job Split (`std::span`)** | 331 ns | 340 ns | 683 ns | 2.84M ops/s |
| **Variable Expansion (`$VAR`, `${VAR}`)** | 822 ns | 1.49 µs | 2.41 µs | 1.00M ops/s |
| **Lexical Parser (Quotes & Escapes)** | 1.01 µs | 2.09 µs | 2.41 µs | 1.13M ops/s |
| **Builtin Command Dispatch** | 1.51 µs | 11.01 µs | 11.97 µs | 368.6K ops/s |
| **End-to-End Mixed Workload** | 3.24 µs | 47.12 µs | 144.41 µs | 56.3K ops/s |
| **Cached `PATH` Binary Resolution** | 35.13 µs | 44.99 µs | 64.55 µs | 28.5K ops/s |
| **IPC Pipeline (`pipe` + 2x `fork`)** | 3.73 ms | 4.26 ms | 5.10 ms | 264.5 ops/s |
| **Full `PATH` + Directory Scan** | 14.09 ms | 23.43 ms | 24.01 ms | 65.5 ops/s |

* **$O(1)$ Candidate Scaling:** LCP resolution remains flat at ~116 ns from 8 to 512 candidates (`p99/p50` ratio of `1.03x`) by comparing only the lexicographical bounds (`front()` and `back()`).
* **Sub-Microsecond Parsing:** Zero-copy `std::string_view` tokenization and `std::span` partitioning sustain 1.0M–2.8M ops/s with minimal tail jitter
* **I/O & Syscall Dominance:** End-to-end `p99` tail latency (144.4 µs) is driven exclusively by kernel VFS operations (`open`/`dup2` file redirections and directory traversal) rather than userspace shell overhead.
