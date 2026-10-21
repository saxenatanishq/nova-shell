#pragma once

#include<iostream>
#include<vector>
#include<set>
#include<string>
#include<string_view>
#include<unistd.h>
#include<sys/wait.h>
#include<filesystem>
#include<optional>
#include<filesystem>
#include<fcntl.h>
#include<span>
namespace fs = std::filesystem;

std::optional<std::pair<std::string_view, std::string_view>> get_directory_and_file(std::string_view);
std::optional<fs::directory_entry> check_for_executable_in_path(std::string_view);
void execute(fs::directory_entry &, std::span<std::string>, bool);
void start_redirect(const char*, int);
void stop_redirect(int);
std::vector<std::string> get_all_possibles(std::string_view cmd);
void handle_job(std::span<std::string>, int, int&);
std::vector<std::string> execute_and_return_output(const std::string &,std::span<char*>);
int handle_pipeline(std::span<std::string>, std::span<std::string>);