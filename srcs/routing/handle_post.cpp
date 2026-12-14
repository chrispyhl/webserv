#include "handle_post.hpp"
#include "default_response.hpp"
#include "handle_helpers.hpp"

#include <cstddef>
#include <ctime>
#include <filesystem> // for std::filesystem:remove
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream> // for std::ostringstream
#include <string>

// no upload directory set: error (script locations often have POST but no upload_dir)
static Response build_no_upload_dir_response(const LocationConfig &location_config)
{
	// 405 Response always needs "allow:" header
	// edge case: "POST" may be theoretically allowed as per config, but is actually illegal without an upload_dir as per server logic
	// including all allowed methods in Response header would contradict this: "allow: GET, POST" --> just need "allow: GET"
	Response response = build_default_response(405); // "Method Not Allowed"
	std::set<std::string> allowed_methods;
	for (const std::string &s : location_config.allowedMethods())
		if (s != "POST")
			allowed_methods.insert(s);
	response.addHeader("allow", build_method_header_value(allowed_methods));
	return (response);
}

static std::string find_content_type_extension(const std::string &content_type)
{
	std::string stripped_header_value = tolower_string(content_type.substr(0, content_type.find(';')));
	return (find_extension(stripped_header_value)); // includes period
}

// no filename? that means request target is upload folder itself; design decision: generate filename
// returns the generated file name including extension
static std::string build_generated_file_name(const std::string &upload_dir_path, const std::string &content_type)
{
	std::time_t t = std::time(nullptr);
	tm tm = *std::localtime(&t);

	std::ostringstream oss;
	oss << std::put_time(&tm, "%Y-%m-%d_%H:%M:%S");
	std::string new_name = "upload_" + oss.str();
	std::string extension = find_content_type_extension(content_type);

	if (identify_disk_path_target(upload_dir_path + "/" + new_name + extension) != NOT_FOUND) // this already exists, so there was a race between two consecutive uploads in the same second --> append "_X" to differenciate files
	{
		std::size_t affix_nbr = 0;
		std::string affix_str = "_" + std::to_string(affix_nbr);
		while (identify_disk_path_target(upload_dir_path + "/" + new_name + affix_str + extension) != NOT_FOUND)
		{
			affix_nbr++;
			affix_str = "_" + std::to_string(affix_nbr);
		}
		new_name += affix_str;
	}
	return (new_name + extension);
}

// write the file! returns the final Response (error or success)
static Response write_upload_file(const std::string &disk_path, const std::string &body, bool overwritten, const std::string &location_header_value)
{
	std::ofstream outfile_stream(disk_path, std::ios::binary); // opens out-file-stream to designated disk location in binary mode
	if (!outfile_stream.is_open()) // missing permission
		return (build_default_response(403)); // "Forbidden"
	outfile_stream.write(body.c_str(), body.length()); // write to stream (empties if something exists = overwrite)
	outfile_stream.close(); // leaves diagnostical data in object even after closing
	if (outfile_stream.fail()) // other error (example: "disk is full")
	{
		std::filesystem::remove(disk_path); // delete unfinished file
		return (build_default_response(500)); // "Internal Server Error"
	}

	Response response(200);
	if (!overwritten)
		response = build_default_response(201);
	else
		response = build_default_response(204);
	response.addHeader("location", location_header_value);

	return (response);
}

Response handle_post(const HttpRequest &req, const LocationConfig &location_config)
{
	bool overwritten = false; // decides if we return 201 "Created" or 204 "No Content" (standard for overwrites)
	std::string location_header_value = req.get_path(); // might need reassignment if no filename is given in request

	if (location_config.uploadDirectory().empty())
		return (build_no_upload_dir_response(location_config));

	// TODO: implement multipart POSTs
	if (req.get_header("content-type").rfind("multipart/form-data", 0) == 0) // checks if string (content-type header value) starts with info signifying multipart upload; "rfind" looks for the last occurance of a string in a string; making it start at 0 forces it to check pos 0; it can't go further left, so it checks just that
		return (build_default_response(501)); // "Not Implemented"

	// extract filename: take request path and replace location path with upload dir path
	std::string disk_path = location_config.uploadDirectory() + req.get_path().substr(location_config.path().length());

	// no filename given? generate one
	if (disk_path == location_config.uploadDirectory())
	{
		std::string file_name = build_generated_file_name(disk_path, req.get_header("content-type"));
		disk_path += "/" + file_name;
		location_header_value += "/" + file_name;
	}

	// see if it targets a folder (illegal) or an existing file () (to be overwritten) or nothing (fresh upload)
	DiskPathTarget path_target = identify_disk_path_target(disk_path);
	switch (path_target)
	{
		case (IS_DIR):
			return (build_default_response(403)); // "Forbidden"; can only upload file
		case (IS_FILE):
			overwritten = true;
			break;
		case (NOT_FOUND):
			break; // folder accessible, but no file = fresh upload
		case (NO_PERM):
			return (build_default_response(403)); // "Forbidden"
		case (OTHER_ERR):
			return (build_default_response(500)); // "Internal Server Error"
		default:
			return (build_default_response(404)); // "Not Found"
	}

	// check if parent folders exist
	std::filesystem::path path(disk_path);
	DiskPathTarget parent_path_target = identify_disk_path_target(path.parent_path());
	if (parent_path_target == NO_PERM)
		return (build_default_response(403)); // "Forbidden"
	if (parent_path_target != IS_DIR)
		return (build_default_response(404)); // "Not Found" / is a file / other error

	return (write_upload_file(disk_path, req.get_body(), overwritten, location_header_value));
}
