#pragma once

#include<vector>
#include<string>
#include<set>
#include<iostream>
#include<termios.h>
#include<unistd.h>
#include<algorithm>
#include<span>
#include<charconv>
#include "builtin.hpp"

template<typename T>
bool contains(const std::vector<T>&a, const T &b){
    for(const auto& x:a){
        if(x == b) return true;
    }
    return false;
}

void update_background_jobs();
std::string_view get_ending(std::string_view);
void enableRawMode(termios&);
void disableRawMode(const termios&);
void handle_auto_complete(std::string &);
std::string_view find_longest(std::span<const std::string>, std::string_view);
int handle_cmds(std::span<std::string>, bool);
std::vector<std::span<std::string>> split_commands(std::span<std::string>);
void execute_complete_statement(std::vector<std::string>&, std::string &, bool&, std::vector<std::string>&);
