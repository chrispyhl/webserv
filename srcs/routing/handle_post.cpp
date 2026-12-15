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
#include <vector>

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

static std::string build_filename_with_numeral(const std::string &file_path)
{
	std::filesystem::path path(file_path);
	std::string file_name = path.filename().string();

	// addition of numeral needed?
	if (identify_disk_path_target(file_path) != NOT_FOUND)
	{
		std::string dir_path = path.parent_path().string() + '/';
		std::string stem = path.stem().string(); // file name without extension
		std::string extension = path.extension().string();
		std::size_t affix_nbr = 0;
		std::string affix_str = "_" + std::to_string(affix_nbr);

		while (identify_disk_path_target(dir_path + stem + affix_str + extension) != NOT_FOUND)
		{
			affix_nbr++;
			affix_str = "_" + std::to_string(affix_nbr);
		}
		return (stem + affix_str + extension);
	}
	// no numeral needed
	return (file_name);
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

	return (build_filename_with_numeral(upload_dir_path + "/" + new_name + extension)); // appends numeral if there was a race condition between two uploads in the same second and a file of that name already exists
}

// write the file unto disk!
static std::size_t write_upload_file(const std::string &disk_path, const std::string &body)
{
	std::ofstream outfile_stream(disk_path, std::ios::binary); // opens out-file-stream to designated disk location in binary mode
	if (!outfile_stream.is_open()) // missing permission
		return (403); // "Forbidden"
	outfile_stream.write(body.c_str(), body.length()); // write to stream
	outfile_stream.close(); // leaves diagnostical data in object even after closing
	if (outfile_stream.fail()) // other error (example: "disk is full")
	{
		std::filesystem::remove(disk_path); // delete unfinished file
		return (500); // "Internal Server Error"
	}
	return (201);
}

// used by raw POST uploads and multipart POST uploads
static Response build_upload_list_response(const std::vector<std::string> &file_paths)
{
	// an empty vector should never reach this function, but sicher ist sicher
	if (file_paths.empty())
		return (build_default_response(500)); // "Internal Server Error"

	Response response = build_default_response(201); // "Created"
	response.addHeader("location", encode_string(file_paths[0])); // got to pick one, so it's just the first (and only for raw POSTs)
	response.addHeader("content-type", "text/html; charset=utf-8"); // charset info handles umlauts and such

	std::string body = "<html>\n";
	body += "<head><title>Upload Success</title></head>\n";
	body += "<body>";
	body += "<h1>List of uploaded files:</h1><hr><pre>\n";
	std::size_t upload_nbr = 1;
	for (const std::string &s : file_paths)
	{
		std::filesystem::path filepath(s);
		std::string file_name = filepath.filename().string();
		body += std::to_string(upload_nbr) + ") "+ "<a href=\"" + encode_string(s) + "\">" + escape_string(file_name) + "</a>\n";
		upload_nbr++;
	}
	body += "</pre><hr></body>";
	body += "</html>";

	response.setBody(body);

	return (response);
}

Response handle_post(const HttpRequest &req, const LocationConfig &location_config)
{
	std::string location_header_value = req.get_path(); // might need reassignment if no filename is given in request or if file needed renaming
	std::filesystem::path req_path(req.get_path());

	if (location_config.uploadDirectory().empty())
		return (build_no_upload_dir_response(location_config));

	// TODO: implement multipart POSTs
	if (req.get_header("content-type").rfind("multipart/form-data", 0) == 0) // checks if string (content-type header value) starts with info signifying multipart upload; "rfind" looks for the last occurance of a string in a string; making it start at 0 forces it to check pos 0; it can't go further left, so it checks just that
		return (build_default_response(501)); // "Not Implemented"

	// build disk_path where the file will actually be saved
	// sub_path = everything that comes after the location path in the request path (starts with "/"); location "/" has nothing to strip
	std::string sub_path = req.get_path();
	if (location_config.path() != "/")
		sub_path = sub_path.substr(location_config.path().length());
	std::string disk_path = location_config.uploadDirectory() + sub_path;

	// no filename given (request targets the location itself)? generate one
	if (sub_path.empty() || sub_path == "/")
	{
		std::string new_file_name = build_generated_file_name(location_config.uploadDirectory(), req.get_header("content-type"));
		// std::filesystem's / operator adds the "/" between folder and name only where needed
		disk_path = (std::filesystem::path(location_config.uploadDirectory()) / new_file_name).string();
		location_header_value = (req_path / new_file_name).string();
	}

	// see if it targets a folder (illegal) or an existing file (needs rename) or nothing (fresh upload)
	DiskPathTarget path_target = identify_disk_path_target(disk_path);
	std::string new_file_name; // might be needed; needs to be declared outside switch
	switch (path_target)
	{
		case (IS_DIR):
			return (build_default_response(403)); // "Forbidden"; can only upload file
		case (IS_FILE): // file with identical name found -> this one needs numeric appendix
			new_file_name = build_filename_with_numeral(disk_path);
			// swap the file name in both paths: same folder (parent path), new name
			disk_path = (std::filesystem::path(disk_path).parent_path() / new_file_name).string();
			location_header_value = (req_path.parent_path() / new_file_name).string();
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

	// check if parent folders exist; attempts to write into a folder that needs to be created are rejected
	std::filesystem::path parent_path = std::filesystem::path(disk_path).parent_path();
	DiskPathTarget parent_path_target = identify_disk_path_target(parent_path);
	if (parent_path_target == NO_PERM)
		return (build_default_response(403)); // "Forbidden"
	if (parent_path_target != IS_DIR)
		return (build_default_response(404)); // "Not Found" / is a file / other error

	std::size_t write_status = write_upload_file(disk_path, req.get_body());
	if (write_status != 201)
		return (build_default_response(write_status)); // "403" Forbidden or "500" Internal Server Error

	return (build_upload_list_response({ location_header_value })); // return Response with HTML body listing the file uploads
}
