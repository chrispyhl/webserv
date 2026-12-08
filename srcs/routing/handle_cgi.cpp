#include "handle_cgi.hpp"
#include "Response.hpp"
#include "default_response.hpp"
#include "handle_helpers.hpp"

#include <filesystem> // for checking cgi path
#include <optional>
#include <unistd.h>
#include <variant>

std::optional<std::variant<Response, CgiOrder>> find_cgi_order(const std::string &req_path, const LocationConfig &location_config)
{
	if (location_config.cgiHandlers().empty())
		return (std::nullopt); // results in "cgi_detector.has_value() == 0"

	// result
	CgiOrder cgi_order;

	std::filesystem::path path(req_path);
	std::filesystem::path scanned_path; // what segments of the Request path we looked at so far

	for (const std::filesystem::path &seg : path) // filesystem::path consists of its segments, all of them also ::path
	{
		scanned_path /= seg;

		if (location_config.cgiHandlers().find(seg.extension()) != location_config.cgiHandlers().end()) // supported extension found
		{
			/*
			SPECIAL EDGE CASE:
			if the scanned path is shorter than the location path when the extension was found, it means that the location path contained a extension-like segment that triggered a false positive
			EXAMPLE:
			- config: "location /apps.py"
			- request: "GET /apps.py/tool/example.py"
				- "apps.py" is a directory, should be ignored
				- "example.py" is an actual script file
			*/
			if (scanned_path.string().size() < location_config.path().size())
				continue;

			std::string disk_path = resolve_to_disk_path(scanned_path, location_config);

			DiskPathTarget target = identify_disk_path_target(disk_path);
			switch (target)
			{
				case (IS_FILE):
					break;
				case (IS_DIR):
					continue; // continues for-loop, not switch
				case (IS_OTHER):
					return (build_default_response(404));
				case (NOT_FOUND):
					return (build_default_response(404));
				case (NO_PERM):
					return (build_default_response(403));
				default:
					return (build_default_response(500));
			}
			cgi_order.interpreter = location_config.cgiHandlers().at(seg.extension());
			cgi_order.script_path = std::filesystem::absolute(disk_path).lexically_normal().string(); // .lexically_normal() tidies up path (removes stuff like unnecessary interim "/./")
			cgi_order.script_name = scanned_path.string();
			cgi_order.path_info = req_path.substr(cgi_order.script_name.size());

			// final gate: check if script can be read by interpreter or executed without one
			int access_result;
			if (cgi_order.interpreter.empty())
				access_result = access(cgi_order.script_path.c_str(), X_OK); // can be executed?
			else
				access_result = access(cgi_order.script_path.c_str(), R_OK); // can be read (by interpreter later)?
			if (access_result != 0)
				return (build_default_response(403));	// any kind of problem leads to error Reponse

			return (cgi_order);
		}
	}
	return (std::nullopt); // results in "cgi_detector.has_value() == 0"
}
