/**
 * @file benchmark_nova.cpp
 * @brief Comprehensive Latency & Throughput Benchmark Suite for Nova Shell
 * 
 * Features:
 * - Pre-generated valid command pools (no invalid command fallbacks)
 * - Per-iteration latency sampling to compute exact p50, p90, p95, p99, and p99.9 percentiles
 * - Silenced STDOUT/STDERR during builtin execution to measure pure shell overhead, not terminal I/O
 * - Covers: Lexical Parsing, Variable Expansion, Span Splitting, PATH Resolution,
 *           Autocomplete & LCP, Builtin Dispatch, Redirections, and Randomized Mixed Workloads
 */

#include <benchmark/benchmark.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

#include "builtin.hpp"
#include "executor.hpp"
#include "parser.hpp"
#include "utils.hpp"

namespace fs = std::filesystem;

// ============================================================================
// Global Benchmark Environment & Valid Command Pool Generator
// ============================================================================

struct ShellBenchEnvironment {
    std::string temp_dir;
    std::string hist_file;
    std::string redir_file;
    std::string comp_script;
    int dev_null_fd = -1;
    int saved_stdout = -1;
    int saved_stderr = -1;

    // Pre-validated command pools
    std::vector<std::string> valid_parse_pool;
    std::vector<std::string> valid_var_expansion_pool;
    std::vector<std::string> valid_builtin_pool;
    std::vector<std::string> valid_exec_names;
    std::vector<std::string> valid_autocomplete_prefixes;
    std::vector<std::string> valid_mixed_workload_pool;

    ShellBenchEnvironment() {
        // 1. Setup temporary sandbox directory
        temp_dir = (fs::temp_directory_path() / "nova_bench_sandbox").string();
        fs::create_directories(temp_dir);
        hist_file = temp_dir + "/bench_history.txt";
        redir_file = temp_dir + "/bench_out.txt";
        comp_script = temp_dir + "/dummy_comp.sh";

        // Create dummy completion script
        int fd = open(comp_script.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0755);
        if (fd != -1) {
            const char* script = "#!/bin/sh\necho \"--help\"\necho \"--version\"\necho \"--verbose\"\n";
            write(fd, script, strlen(script));
            close(fd);
        }

        // Create dummy files in sandbox for autocomplete tests
        for (int i = 0; i < 20; ++i) {
            std::string fname = temp_dir + "/file_target_" + std::to_string(i) + ".txt";
            int f = open(fname.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (f != -1) close(f);
        }

        // 2. Initialize Shell State
        setenv("HISTFILE", hist_file.c_str(), 1);
        init_path_cache();

        // Populate valid shell variables for expansion benchmarks
        variables["USER"] = "nova_bench";
        variables["WORKSPACE"] = temp_dir;
        variables["BUILD_TYPE"] = "Release";
        variables["THREADS"] = "16";
        variables["TARGET_ARCH"] = "x86_64";
        for (int i = 0; i < 50; ++i) {
            variables["VAR_" + std::to_string(i)] = "value_payload_" + std::to_string(i);
        }

        // Seed history with valid commands
        history_cmds.clear();
        history_cmds.reserve(500);
        for (int i = 0; i < 200; ++i) {
            history_cmds.push_back("echo historical_command_" + std::to_string(i));
        }
        write_history(hist_file.c_str(), false);
        load_history(hist_file.c_str());

        // 3. Discover actual valid executables on the host system's cached PATH
        const auto& paths = get_cached_path();
        std::error_code ec;
        for (const auto& p : paths) {
            if (!fs::is_directory(p, ec)) continue;
            for (const auto& entry : fs::directory_iterator(p, ec)) {
                if (access(entry.path().c_str(), X_OK) == 0 && entry.is_regular_file(ec)) {
                    std::string name = entry.path().filename().string();
                    if (!name.empty() && name.size() >= 2) {
                        valid_exec_names.push_back(name);
                    }
                    if (valid_exec_names.size() >= 64) break;
                }
            }
            if (valid_exec_names.size() >= 64) break;
        }
        if (valid_exec_names.empty()) {
            valid_exec_names = {"ls", "cat", "echo", "grep", "env", "true"};
        }

        // 4. Construct Valid Command Pools
        valid_parse_pool = {
            "echo hello world from nova shell",
            "echo 'single quoted string with   multiple   spaces'",
            "echo \"double quoted string with \\\"escaped quotes\\\" and \\\\ slash\"",
            "cd " + temp_dir,
            "pwd",
            "type echo pwd cd history declare jobs complete",
            "declare BENCH_KEY=bench_value_12345",
            "declare -p USER",
            "history 15",
            "complete -C " + comp_script + " custom_cmd",
            "echo \"mixed 'quotes' inside double\" 'and \"double\" inside single'\\ with\\ escaped\\ spaces"
        };

        valid_var_expansion_pool = {
            "echo $USER",
            "echo ${USER}_profile_active",
            "echo $WORKSPACE/${BUILD_TYPE}/bin",
            "echo $VAR_1 $VAR_10 ${VAR_25} $TARGET_ARCH",
            "declare NEW_PATH=${WORKSPACE}/build_${THREADS}"
        };

        valid_builtin_pool = {
            "pwd",
            "echo benchmark test payload string",
            "echo 'quoted payload without variable expansion'",
            "type echo",
            "type pwd cd history declare",
            "type " + valid_exec_names.front(),
            "declare TEMP_VAR=1024",
            "declare -p USER",
            "declare -p WORKSPACE",
            "cd " + temp_dir,
            "jobs",
            "complete -C " + comp_script + " mycmd",
            "complete -p mycmd",
            "history 5"
        };

        valid_autocomplete_prefixes = {
            "ec", "pw", "his", "dec", "com", "jo", "ty",
            temp_dir + "/file_target_1"
        };
        for (size_t i = 0; i < std::min<size_t>(10, valid_exec_names.size()); ++i) {
            if (valid_exec_names[i].size() >= 2) {
                valid_autocomplete_prefixes.push_back(valid_exec_names[i].substr(0, 2));
            }
        }

        // Mixed realistic valid shell workload (Builtins + Vars + Redirections)
        valid_mixed_workload_pool = valid_builtin_pool;
        valid_mixed_workload_pool.insert(
            valid_mixed_workload_pool.end(),
            valid_var_expansion_pool.begin(),
            valid_var_expansion_pool.end()
        );
        valid_mixed_workload_pool.push_back("echo redirected_output_line > " + redir_file);
        valid_mixed_workload_pool.push_back("pwd >> " + redir_file);
        valid_mixed_workload_pool.push_back("type echo pwd 1>> " + redir_file);

        // 5. Open /dev/null for silencing stdout/stderr during hot-loop builtin execution
        dev_null_fd = open("/dev/null", O_WRONLY);
    }

    void silence_io() {
        if (dev_null_fd != -1) {
            saved_stdout = dup(STDOUT_FILENO);
            saved_stderr = dup(STDERR_FILENO);
            dup2(dev_null_fd, STDOUT_FILENO);
            dup2(dev_null_fd, STDERR_FILENO);
        }
    }

    void restore_io() {
        if (saved_stdout != -1) {
            dup2(saved_stdout, STDOUT_FILENO);
            close(saved_stdout);
            saved_stdout = -1;
        }
        if (saved_stderr != -1) {
            dup2(saved_stderr, STDERR_FILENO);
            close(saved_stderr);
            saved_stderr = -1;
        }
    }

    ~ShellBenchEnvironment() {
        restore_io();
        if (dev_null_fd != -1) close(dev_null_fd);
        std::error_code ec;
        fs::remove_all(temp_dir, ec);
    }
};

static ShellBenchEnvironment& get_env() {
    static ShellBenchEnvironment env;
    return env;
}

// ============================================================================
// Percentile & Latency Distribution Helper
// ============================================================================

static void attach_latency_percentiles(benchmark::State& state, std::vector<double>& samples_ns) {
    if (samples_ns.empty()) return;
    std::sort(samples_ns.begin(), samples_ns.end());

    auto pct = [&](double p) -> double {
        double idx = (p / 100.0) * static_cast<double>(samples_ns.size() - 1);
        size_t lo = static_cast<size_t>(std::floor(idx));
        size_t hi = static_cast<size_t>(std::ceil(idx));
        double frac = idx - static_cast<double>(lo);
        return samples_ns[lo] * (1.0 - frac) + samples_ns[hi] * frac;
    };

    double sum = std::accumulate(samples_ns.begin(), samples_ns.end(), 0.0);
    double mean = sum / static_cast<double>(samples_ns.size());
    double p50 = pct(50.0);
    double p90 = pct(90.0);
    double p95 = pct(95.0);
    double p99 = pct(99.0);
    double p999 = pct(99.9);

    state.counters["p50_ns"] = benchmark::Counter(p50);
    state.counters["p90_ns"] = benchmark::Counter(p90);
    state.counters["p95_ns"] = benchmark::Counter(p95);
    state.counters["p99_ns"] = benchmark::Counter(p99);
    state.counters["p99.9_ns"] = benchmark::Counter(p999);
    state.counters["TailRatio(p99/p50)"] = benchmark::Counter(p50 > 0.0 ? (p99 / p50) : 0.0);
    state.counters["Mean_ns"] = benchmark::Counter(mean);
}

// ============================================================================
// 1. Lexical Parser & Variable Expansion Benchmarks
// ============================================================================

static void BM_Parse_RandomValidCommands(benchmark::State& state) {
    auto& env = get_env();
    const auto& pool = env.valid_parse_pool;
    std::mt19937_64 rng(42);
    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);

    std::vector<double> latencies;
    latencies.reserve(100000);

    for (auto _ : state) {
        std::string_view cmd = pool[dist(rng)];
        auto t0 = std::chrono::steady_clock::now();
        auto tokens = parse(cmd);
        benchmark::DoNotOptimize(tokens);
        auto t1 = std::chrono::steady_clock::now();

        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 250000) latencies.push_back(ns);
    }

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_Parse_RandomValidCommands)->UseManualTime();

static void BM_Parse_VariableExpansion(benchmark::State& state) {
    auto& env = get_env();
    const auto& pool = env.valid_var_expansion_pool;
    std::mt19937_64 rng(101);
    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);

    std::vector<double> latencies;
    latencies.reserve(100000);

    for (auto _ : state) {
        std::string_view cmd = pool[dist(rng)];
        auto t0 = std::chrono::steady_clock::now();
        auto tokens = parse(cmd);
        benchmark::DoNotOptimize(tokens);
        auto t1 = std::chrono::steady_clock::now();

        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 250000) latencies.push_back(ns);
    }

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_Parse_VariableExpansion)->UseManualTime();

// ============================================================================
// 2. Zero-Copy Span Command Splitting & LCP Benchmarks
// ============================================================================

static void BM_SplitCommands_ZeroCopySpan(benchmark::State& state) {
    get_env();
    std::vector<std::string> tokens = {
        "echo", "job1", "&", "pwd", "&", "type", "echo", "&", "declare", "A=1", "&", "history", "5"
    };

    std::vector<double> latencies;
    latencies.reserve(100000);

    for (auto _ : state) {
        auto t0 = std::chrono::steady_clock::now();
        auto spans = split_commands(tokens);
        benchmark::DoNotOptimize(spans);
        auto t1 = std::chrono::steady_clock::now();

        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 250000) latencies.push_back(ns);
    }

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_SplitCommands_ZeroCopySpan)->UseManualTime();

static void BM_Autocomplete_LCP_SortedSpan(benchmark::State& state) {
    get_env();
    std::vector<std::string> sorted_candidates;
    int count = static_cast<int>(state.range(0));
    sorted_candidates.reserve(count);
    for (int i = 0; i < count; ++i) {
        sorted_candidates.push_back("nova_command_target_prefix_" + std::to_string(1000 + i));
    }
    std::sort(sorted_candidates.begin(), sorted_candidates.end());
    std::string_view prefix = "nova_command_";

    std::vector<double> latencies;
    latencies.reserve(100000);

    for (auto _ : state) {
        auto t0 = std::chrono::steady_clock::now();
        std::string_view lcp = find_longest(sorted_candidates, prefix);
        benchmark::DoNotOptimize(lcp);
        auto t1 = std::chrono::steady_clock::now();

        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 250000) latencies.push_back(ns);
    }

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_Autocomplete_LCP_SortedSpan)->Arg(8)->Arg(64)->Arg(512)->UseManualTime();

// ============================================================================
// 3. PATH Lookup & Autocomplete Candidate Discovery
// ============================================================================

static void BM_PathResolution_ValidExecutables(benchmark::State& state) {
    auto& env = get_env();
    const auto& execs = env.valid_exec_names;
    std::mt19937_64 rng(202);
    std::uniform_int_distribution<size_t> dist(0, execs.size() - 1);

    std::vector<double> latencies;
    latencies.reserve(100000);

    for (auto _ : state) {
        std::string_view target = execs[dist(rng)];
        auto t0 = std::chrono::steady_clock::now();
        auto entry = check_for_executable_in_path(target);
        benchmark::DoNotOptimize(entry);
        auto t1 = std::chrono::steady_clock::now();

        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 250000) latencies.push_back(ns);
    }

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_PathResolution_ValidExecutables)->UseManualTime();

static void BM_Autocomplete_GetAllPossibles(benchmark::State& state) {
    auto& env = get_env();
    const auto& prefixes = env.valid_autocomplete_prefixes;
    std::mt19937_64 rng(303);
    std::uniform_int_distribution<size_t> dist(0, prefixes.size() - 1);

    std::vector<double> latencies;
    latencies.reserve(50000);

    for (auto _ : state) {
        std::string_view prefix = prefixes[dist(rng)];
        auto t0 = std::chrono::steady_clock::now();
        auto matches = get_all_possibles(prefix);
        benchmark::DoNotOptimize(matches);
        auto t1 = std::chrono::steady_clock::now();

        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 100000) latencies.push_back(ns);
    }

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_Autocomplete_GetAllPossibles)->UseManualTime();

// ============================================================================
// 4. Builtin Execution & Full End-to-End Shell Dispatch (Random Valid Pool)
// ============================================================================

static void BM_BuiltinExecution_RandomValid(benchmark::State& state) {
    auto& env = get_env();
    // Pre-parse all valid builtin commands so we isolate builtin execution latency
    std::vector<std::vector<std::string>> parsed_builtins;
    for (const auto& raw : env.valid_builtin_pool) {
        parsed_builtins.push_back(parse(raw));
    }

    std::mt19937_64 rng(404);
    std::uniform_int_distribution<size_t> dist(0, parsed_builtins.size() - 1);

    std::vector<double> latencies;
    latencies.reserve(100000);

    env.silence_io();
    for (auto _ : state) {
        // Copy token vector because `cd ~` or redirections may mutate the span in-place
        std::vector<std::string> cmd_tokens = parsed_builtins[dist(rng)];
        auto t0 = std::chrono::steady_clock::now();
        handle_builtin(cmd_tokens);
        auto t1 = std::chrono::steady_clock::now();

        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 250000) latencies.push_back(ns);
    }
    env.restore_io();

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_BuiltinExecution_RandomValid)->UseManualTime();

static void BM_EndToEnd_MixedValidWorkload(benchmark::State& state) {
    auto& env = get_env();
    const auto& pool = env.valid_mixed_workload_pool;
    std::mt19937_64 rng(505);
    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);

    std::vector<double> latencies;
    latencies.reserve(100000);

    env.silence_io();
    for (auto _ : state) {
        const std::string& raw_line = pool[dist(rng)];
        auto t0 = std::chrono::steady_clock::now();

        std::vector<std::string> cmds = parse(raw_line);
        if (!cmds.empty()) {
            auto cmd_spans = split_commands(cmds);
            int status = handle_cmds(cmd_spans.back(), false);
            benchmark::DoNotOptimize(status);
        }

        auto t1 = std::chrono::steady_clock::now();
        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 250000) latencies.push_back(ns);
    }
    env.restore_io();

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_EndToEnd_MixedValidWorkload)->UseManualTime();

// ============================================================================
// 5. IPC Pipeline & Fork/Exec Process Lifecycle Benchmark
// ============================================================================

static void BM_IPC_Pipeline_BuiltinToBuiltin(benchmark::State& state) {
    auto& env = get_env();
    std::vector<std::string> pipeline_cmd = {"echo", "nova_ipc_benchmark_payload", "|", "pwd"};

    std::vector<double> latencies;
    latencies.reserve(10000);

    env.silence_io();
    for (auto _ : state) {
        std::vector<std::string> tokens = pipeline_cmd;
        auto t0 = std::chrono::steady_clock::now();
        int status = handle_cmds(tokens, true);
        benchmark::DoNotOptimize(status);
        auto t1 = std::chrono::steady_clock::now();

        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        state.SetIterationTime(ns * 1e-9);
        if (latencies.size() < 20000) latencies.push_back(ns);
    }
    env.restore_io();

    state.SetItemsProcessed(state.iterations());
    attach_latency_percentiles(state, latencies);
}
BENCHMARK(BM_IPC_Pipeline_BuiltinToBuiltin)->UseManualTime()->Iterations(500);

int main(int argc, char** argv) {
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return 0;
}