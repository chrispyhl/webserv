#include "handle_get.hpp"
#include "LocationConfig.hpp"
#include "Request.hpp"
#include "Response.hpp"
#include "ServerConfig.hpp"
#include "default_response.hpp"
#include "handle_helpers.hpp"

#include <filesystem> // for std::filesystem::path
#include <fstream> // for std::ifstream
#include <set>
#include <sstream> // for std::ostringstream
#include <string>
#include <system_error> // for std::error_code
#include <vector>

static Response build_get_file_response(const std::string &disk_path)
{
	// open filestream in binary mode
	std::ifstream filestream(disk_path, std::ios_base::binary);
	// check if readable (catches "chmod 000")
	if (!filestream.is_open())
		return (build_default_response(403));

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

// converts string to percent encoding for usage within <href> (% + 2-digit-hexcode for specific chars that are otherwise not displayable)
static std::string encode_string(const std::string &str)
{
	std::string res;
	std::string safe_chars = "-._~/";
	std::string hex_chars = "0123456789ABCDEF";
	for (char signed_c : str)
	{
		unsigned char c = static_cast<unsigned char>(signed_c);
		// character fine to copy as is?
		if (isdigit(c) || isalpha(c) || safe_chars.find(c) != std::string::npos)
			res += c;
		// character needs conversion!
		else
		{
			res += "%";
			// example: SPACE is decimal 32; first digit is (32/16=)2; second digit is (32%16=)0 --> code: "%20"
			res += hex_chars[c / 16]; // ((c < 16) == 0) leads to a 0 being added; great, since percent codes always need two digits
			res += hex_chars[c % 16];
		}
	}
	return (res);
}

// converts string to include specific HTML-escaped characters for presented HTML text
static std::string escape_string(const std::string &str)
{
	std::string res;
	for (const char c : str)
	{
		switch (c)
		{
			case ('<'):
				res += "&lt;"; // = "less than"
				break;
			case ('>'):
				res += "&gt;"; // = "greater than"
				break;
			case ('&'):
				res += "&amp;"; // = ampersand
				break;
			case ('\"'):
				res += "&quot;"; // = quote
				break;
			default:
				res += c;
		}
	}
	return (res);
}

static Response build_autoindex_response(const std::string &disk_path, const HttpRequest &req)
{
	std::error_code ec;
	std::filesystem::directory_iterator dir_it(disk_path, ec);
	// chose std::set since they auto-sort entries
	std::set<std::string> files;
	std::set<std::string> dirs;

	// something went wrong: most likely folder can be entered but not read
	if (ec)
		return (build_default_response(403)); // "Forbidden"

	// dir_it is smart: .begin() = the iterator itself, .end() = an empty directory_iterator, so a range-based for loop works
	for (const std::filesystem::directory_entry &entry : dir_it)
	{
		std::filesystem::path entry_path = entry.path(); // whole path to entry
		std::filesystem::path entry_filename = entry_path.filename(); // just the file name of entry
		std::string entry_filename_str = entry_filename.string(); // file name as string
		// nginx emulation: don't present hidden files
		if (entry_filename_str[0] != '.')
		{
			if (entry.is_directory())
			{
				entry_filename_str += "/"; // append "/" to signify directory in output
				dirs.insert(entry_filename_str);
			}
			else
				files.insert(entry_filename_str);
		}
	}

	// directories are listed first
	std::vector<std::string> list;
	list.insert(list.end(), dirs.begin(), dirs.end());
	list.insert(list.end(), files.begin(), files.end());

	// build page
	std::string req_path = req.get_path();
	if (req_path != "/")
		req_path += "/";
	std::string body = "<html>\n";
	body += "<head><title>Index of " + escape_string(req_path) + "</title></head>\n";
	body += "<body>";
	body += "<h1>Index of " + escape_string(req_path) + "</h1><hr><pre>\n";
	if (req_path != "/") // safeguard: can't escape beyond server root
		body += "<a href=\"" + encode_string(req_path) + "../\">../</a>\n";
	for (const std::string &s : list)
		body += "<a href=\"" + encode_string(req_path + s) + "\">" + escape_string(s) + "</a>\n";
	body += "</pre><hr></body>";
	body += "</html>";

	Response res(200);
	res.addHeader("content-type", "text/html");
	res.setBody(body);

	return (res);
}

/*
	- unlike GET for files, a folder can't (or shouldn't) be sent per Response
	- answer can be one of three kinds:
		1) index file: most website-folders have index.html; config file lists which file names to try, first one that exists gets sent
		2) folder listing: if there is no index file, but "autoindex on"; HTML page gets built on the fly, listing folder's contents
		3) error: 403 Forbidden
*/
static Response handle_get_directory(const std::string &disk_path, const LocationConfig &location_config, const HttpRequest &req)
{
	// CASE 1: index file
	std::filesystem::path path(disk_path);
	for (const std::string &file : location_config.indexFiles())
	{
		// std::filesystem has a / operator to join a path + a path/a string which handles missing '/' between components
		std::filesystem::path joined_path = path / file;
		// this turns path back into a string and sees if it points at a file
		std::string joined_path_string = joined_path.string();
		DiskPathTarget path_target = identify_disk_path_target(joined_path_string);
		if (path_target == NO_PERM)
			return (build_default_response(403));
		if (path_target == IS_FILE)
			return (build_get_file_response(joined_path_string));
	}

	// CASE 2: folder listing
	if (location_config.autoIndex())
		return (build_autoindex_response(disk_path, req));

	// CASE 3: error
	return (build_default_response(403)); // "Forbidden" = nginx behavior
}

Response handle_get(const HttpRequest &req, const ServerConfig &server_config, const LocationConfig &location_config)
{
	// configured error pages will need server_config later
	(void)server_config;

	std::string disk_path = resolve_to_disk_path(req.get_path(), location_config);
	DiskPathTarget target_type = identify_disk_path_target(disk_path);
	if (target_type == NOT_FOUND)
		return (build_default_response(404));
	if (target_type == NO_PERM)
		return (build_default_response(403));
	if (target_type == OTHER_ERR)
		return (build_default_response(500));
	if (target_type == IS_FILE)
		return (build_get_file_response(disk_path));
	if (target_type == IS_DIR)
		return (handle_get_directory(disk_path, location_config, req));
	// only possibility left: IS_OTHER, which means its a device file (like /dev/zero), a socket or a named pipe
	return (build_default_response(404)); // "Not Found", nginx behavior
}
