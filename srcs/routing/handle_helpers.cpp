#include "handle_helpers.hpp"

#include "LocationConfig.hpp"
#include "default_response.hpp"
#include "utils.hpp"

#include <filesystem>
#include <fstream> // for std::ifstream
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <utility> // for std::pair

static const std::map<std::string, std::string> EXTENSION_CATALOGUE = {
	{ ".html", "text/html" },
	{ ".htm", "text/html" },
	{ ".css", "text/css" },
	{ ".js", "text/javascript" },
	{ ".txt", "text/plain" },
	{ ".json", "application/json" },
	{ ".png", "image/png" },
	{ ".jpg", "image/jpeg" },
	{ ".jpeg", "image/jpeg" },
	{ ".gif", "image/gif" },
	{ ".svg", "image/svg+xml" },
	{ ".ico", "image/x-icon" },
	{ ".webp", "image/webp" },
	{ ".pdf", "application/pdf" }
};

std::string find_extension(const std::string &value)
{
	for (const std::pair<const std::string, std::string> &p : EXTENSION_CATALOGUE)
		if (p.second == value)
			return (p.first);

	return ("");
}

// to be used to find the actual server disk locations of files and directories targeted by GET and DELETE methods
std::string resolve_to_disk_path(const std::string &req_path, const LocationConfig &location_config)
{
	// the path from the request (req_path) is guaranteed to start with the location path
	// otherwise, this location wouldn't have been chosen

	// .inheritedRoot() = location inherits root from server = the location path sits on the server root
	if (location_config.inheritedRoot())
		return (location_config.root() + req_path);

	// !.inheritedRoot() = location has own root directive = replaces location path

	// edge case: req_path is "/location" (looking for a folder), location_path is also "/location"
	if (req_path == location_config.path())
		return (location_config.root());

	// location "/": nothing to strip
	if (location_config.path() == "/")
		return (location_config.root() + req_path);

	std::string stripped_req_path = req_path.substr(location_config.path().size());
	return (location_config.root() + stripped_req_path);

	// TODO: see later if double slash sanitation ever gets necessary

	// // sanitize any double forward slashes (request path does not come trimmed)
	// std::string res;
	// bool found_slash = false;
	// for (const char c : disk_path)
	// {
	// 	if (c == '/')
	// 	{
	// 		if (found_slash)
	// 			continue;
	// 		found_slash = true;
	// 	}
	// 	else
	// 		found_slash = false;
	// 	res += c;
	// }
	// return (res);
}

DiskPathTarget identify_disk_path_target(const std::string &disk_path)
{
	// object that stores parameter-output of status check (would throw without it)
	std::error_code ec;
	// filesystem version of the disk path
	std::filesystem::path path(disk_path);
	// holds the type of what's at the path; status.type() == none + ec set if it couldn't even look
	std::filesystem::file_status status = std::filesystem::status(path, ec);
	std::filesystem::file_type status_type = status.type();

	switch (status_type)
	{
		case (std::filesystem::file_type::not_found):
			return (NOT_FOUND);
		case (std::filesystem::file_type::none):
		{
			if (ec == std::errc::permission_denied)
				return (NO_PERM);
			return (OTHER_ERR); // couldn't even look for some other reason than "no permission"
		}
		case (std::filesystem::file_type::regular):
			return (IS_FILE);
		case (std::filesystem::file_type::directory):
			return (IS_DIR);
		default:
			return (IS_OTHER); // something other than a file or folder, such as a device or socket
	}
}

std::string get_content_type(const std::string &disk_path)
{
	// filesystem has .extension() method that returns extension (including dot)
	// method is aware of traps like ".hiddenfile" and "./path.example/file"
	std::filesystem::path path(disk_path);
	std::string extension = tolower_string(path.extension().string());

	auto res_it = EXTENSION_CATALOGUE.find(extension);
	// fallback: default MIME (Multipurpose Internet Mail Extensions) type for unknown files
	if (res_it == EXTENSION_CATALOGUE.end())
		return ("application/octet-stream");
	else
		return (res_it->second);
}

Response build_file_response(const std::string &disk_path)
{
	// open filestream in binary mode
	std::ifstream filestream(disk_path, std::ios_base::binary);
	// check if readable (catches "chmod 000")
	if (!filestream.is_open())
		return (build_default_response(403)); // "Forbidden"

	// every stream has internal buffer object; filestream can write its whole content into std::ostringstream's buffer with ">>"
	std::ostringstream buffer_dump;
	filestream >> buffer_dump.rdbuf();
	// if something went wrong (like disk error) while reading, filestream stops before the end of the file and its eof flag stays unset
	// extremely rare, but checked here anyway
	if (!filestream.eof())
		return (build_default_response(500));

	Response res(200);
	res.addHeader("content-type", get_content_type(disk_path));
	res.setBody(buffer_dump.str());

	return (res);
}

std::string build_method_header_value(const std::set<std::string> &allowed_methods)
{
	std::string header;
	for (const std::string &s : allowed_methods)
	{
		if (!header.empty())
			header += ", ";
		header += s;
	}
	return (header);
}
