#pragma once

#include "LocationConfig.hpp"
#include "Response.hpp"

#include <set>
#include <string>

enum DiskPathTarget
{
	IS_FILE,
	IS_DIR,
	IS_OTHER,
	NOT_FOUND,
	NO_PERM,
	OTHER_ERR
};

std::string find_extension(const std::string &value);
std::string resolve_to_disk_path(const std::string &req_path, const LocationConfig &location_config);
DiskPathTarget identify_disk_path_target(const std::string &disk_path);
std::string get_content_type(const std::string &disk_path);
Response build_file_response(const std::string &disk_path);
std::string build_method_header_value(const std::set<std::string> &allowed_methods);
std::string encode_string(const std::string &str);
std::string escape_string(const std::string &str);
