#include "handle_post.hpp"
#include "default_response.hpp"
#include "handle_helpers.hpp"

#include <algorithm>
#include <cstddef>
#include <ctime>
#include <filesystem> // for std::filesystem:remove
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream> // for std::ostringstream
#include <string>
#include <utility>
#include <vector>

struct MultipartPart
{
		std::map<std::string, std::string> headers;
		std::string content;
};

enum VerifyResult
{
	FAIL,
	PASS,
	Ignore
};

static const std::vector<std::string> MULTIPART_BODY_HEADERS = {
	"content-disposition",
	"content-type",
	"content-transfer-encoding"
};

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
		body += std::to_string(upload_nbr) + ") " + "<a href=\"" + encode_string(s) + "\">" + escape_string(file_name) + "</a>\n";
		upload_nbr++;
	}
	body += "</pre><hr></body>";
	body += "</html>";

	response.setBody(body);

	return (response);
}

static VerifyResult verify_multipart_header(const std::pair<std::string, std::string> &header)
{
	if (header.first.find_first_of(" \t") != std::string::npos)
		return (FAIL); // key can't contain whitespace

	if (std::find(MULTIPART_BODY_HEADERS.begin(), MULTIPART_BODY_HEADERS.end(), header.first) == MULTIPART_BODY_HEADERS.end())
		return (Ignore); // unknown header keys are ignored

	return (PASS);
}

static std::map<std::string, std::string> parse_multipart_body_header(const std::string &str)
{
	std::map<std::string, std::string> headers;

	std::istringstream iss(str);
	std::string line;
	while (std::getline(iss, line))
	{
		if (!line.empty())
		{
			if (line.back() == '\r')
				line.pop_back(); // remove '\r' (every line ends in "\r\n" and std::getline strips the '\n)
			else
				return { }; // malformed header section
		}

		std::pair<std::string, std::string> header;
		std::size_t colon_pos = line.find(':');
		if (colon_pos == std::string::npos)
			return { }; // no headers = rejected
		header.first = tolower_string(line.substr(0, colon_pos));
		header.second = trim_leading_trailing_chars(line.substr(colon_pos + 1), " \t");
		VerifyResult header_verification = verify_multipart_header(header);
		if (header_verification == FAIL)
			return { };
		else if (header_verification == PASS)
		{
			if (headers.count(header.first) != 0)
				return { }; // duplicates are rejected
			headers.insert(header);
		}
	}

	if (headers.count("content-disposition") == 0)
		return { }; // this header must exist

	return (headers);
}

static std::vector<MultipartPart> parse_multipart_body(const std::string &body, const std::string &delim)
{
	std::vector<MultipartPart> parts;
	std::size_t delim_len = delim.length();
	std::size_t pos = body.find(delim);
	if (pos == std::string::npos)
		return { }; // return empty so caller can return 400 "Bad Request"
	pos += delim_len; // skip opening delimiter
	while (pos != std::string::npos)
	{
		std::string after_delim = body.substr(pos, 2);
		if (after_delim == "--") // last delimiter found!
			break;
		if (after_delim == "\r\n") // not the last one
			pos += 2; // skip "\r\n"
		else // malformed body
			return { };

		MultipartPart part;
		// extract headers
		std::size_t header_end = body.find("\r\n\r\n", pos); // finds empty line = end of header
		if (header_end == std::string::npos || header_end > body.find(delim, pos)) // no empty line in the whole rest of body OR the next delimiter got skipped
			return { };
		part.headers = parse_multipart_body_header(body.substr(pos, header_end + 2 - pos)); // + 2, so one "\r\n" is included (for std::getline)
		if (part.headers.empty())
			return { };
		pos = header_end + 4; // skips "\r\n\r\n"
		// extract binary file code
		std::size_t content_end = body.find("\r\n" + delim, pos);
		if (content_end == std::string::npos)
			return { };
		part.content = body.substr(pos, content_end - pos);
		parts.push_back(part);

		pos = body.find(delim, pos) + delim_len; // put pos after next delimiter
	}

	return (parts);
}

static Response build_multipart_response(const HttpRequest &req, const LocationConfig &location_config)
{
	// STEP 1) extract delimiter from header
	// example header: "Content-Type: multipart/form-data; boundary="--abc123"; charset=utf-8";
	const std::string &header = req.get_header("content-type");
	std::string header_lc = tolower_string(header); // lowercase copy since we could be looking for "boundary=" or "Boundary="
	std::size_t boundary_pos = header_lc.find("boundary=");
	if (boundary_pos == std::string::npos)
		return (build_default_response(400)); // "Bad Request"
	std::size_t delim_start = boundary_pos + 9; // 9 == length of "boundary="
	std::size_t delim_end = header_lc.find(";", delim_start); // either ends in ";" or string end (npos)
	std::string delim;
	delim = header.substr(delim_start, delim_end - delim_start); // if end == npos: npos - start means "std::string len max - start pos", resuling in a huge number, guaranteed to include the whole rest of the string

	// STEP 1.1) trim delimiter
	delim = trim_leading_trailing_chars(delim, " \t");
	if (delim.empty())
		return (build_default_response(400)); // "Bad Request"
	// STEP 1.2) quotes removal
	std::size_t quote_c = std::count(delim.begin(), delim.end(), '\"');
	if (quote_c > 0)
	{
		if (quote_c != 2 || !(delim.front() == '\"' && delim.back() == '\"') || delim.length() == 2) // not exactly two quotes OR quotes not at start + end OR its just two quotes
			return (build_default_response(400)); // "Bad Request"
		delim = delim.substr(1, delim.length() - 2); // len -2, since we need to substract the first and the last quote
	}
	else // no quotes? then whitespace is illegal
		if (delim.find_first_of(" \t") != std::string::npos)
			return (build_default_response(400)); // "Bad Request"
	if (isspace(static_cast<unsigned char>(delim.back()))) // can't ever end in whitespace (it may start with whitespace for some reason)
		return (build_default_response(400)); // "Bad Request"
	// STEP 1.3) add separator
	delim = "--" + delim; // actual delimitors always have "--" prepended + "--" appended when its the closing one

	// STEP 2) parse body
	std::vector<MultipartPart> parts = parse_multipart_body(req.get_body(), delim);
	if (parts.empty())
		return (build_default_response(400)); // "Bad Request"

	// STEP 3) write files

	// STEP 4) return Response

	// DEBUG
	(void)location_config;

	std::cout << "DEBUG: content-type:" << req.get_header("content-type") << "\n";
	std::cout << "DEBUG: delimiter: \"" << delim << "\"\n";

	Response res(200);
	return (res);
}

Response handle_post(const HttpRequest &req, const LocationConfig &location_config)
{
	std::string location_header_value = req.get_path(); // might need reassignment if no filename is given in request or if file needed renaming
	std::filesystem::path req_path(req.get_path());

	if (location_config.uploadDirectory().empty())
		return (build_no_upload_dir_response(location_config));

	if (req.get_header("content-type").rfind("multipart/form-data", 0) == 0) // checks if string (content-type header value) starts with info signifying multipart upload; "rfind" looks for the last occurance of a string in a string; making it start at 0 forces it to check pos 0; it can't go further left, so it checks just that
		return (build_multipart_response(req, location_config));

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
