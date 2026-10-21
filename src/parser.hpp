#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <cstdlib>
#include <cctype>
#include "builtin.hpp"

std::vector<std::string> parse(std::string_view);
std::vector<std::string> split_path(const char*);
void init_path_cache();
const std::vector<std::string> & get_cached_path();