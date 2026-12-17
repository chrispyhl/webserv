#pragma once

#include <cstddef>
#include <string>
#include <vector>

std::string tolower_string(const std::string &str);
bool isdigit_string(const std::string &str);
std::size_t string_to_size_t(const std::string &str);
std::string trim_trailing_forward_slashes(const std::string &str);
std::string trim_leading_trailing_chars(const std::string &str, const std::string &to_trim);

template <typename T>
bool vector_contains(const std::vector<T> &vector, const T &value);

#include "utils.tpp"
