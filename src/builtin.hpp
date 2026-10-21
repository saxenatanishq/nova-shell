#pragma once

#include<iostream>
#include<string>
#include<vector>
#include<set>
#include<map>
#include<unordered_map>
#include<optional>
#include<filesystem>
#include<string_view>
#include<span>
#include "utils.hpp"

namespace fs = std::filesystem;

extern std::set<int> free_job_nos;
extern std::set<int> occupied_job_nos;

extern std::vector<std::string> builtins;
extern std::unordered_map<std::string, std::string> complete_map;

enum class job_status{Running, Done};
struct job_record {
    int job_number;
    pid_t process_id;
    std::string command_string;
    job_status js;
};

extern std::map<int,job_record> jobs_map;
extern int last, second_last;
extern std::vector<std::string> history_cmds;

extern std::unordered_map<std::string, std::string> variables;

bool is_builtin(std::string_view);
void handle_type(std::span<std::string>);
void handle_echo(std::span<std::string>);
void handle_pwd(std::span<std::string>);
void handle_cd(std::span<std::string>);
void handle_jobs(std::span<std::string>);
void handle_complete(std::span<std::string>);
void load_history(const char*);
void write_history(const char*, bool);
void handle_history(std::span<std::string>);
void handle_builtin(std::span<std::string>);
void handle_redirections(std::span<std::string> &, int &);
void update_background_jobs();