#include "route_request.hpp"

#include "Config.hpp"
#include "ListenAddress.hpp"
#include "LocationConfig.hpp"
#include "Request.hpp"
#include "Response.hpp"
#include "ServerConfig.hpp"
#include "default_response.hpp"
#include "handle_cgi.hpp"
#include "handle_delete.hpp"
#include "handle_get.hpp"
#include "handle_helpers.hpp"
#include "utils.hpp"

#include <map>
#include <set>
#include <string>
#include <variant>
#include <vector>

static std::string build_method_header_value(const std::set<std::string> &allowed_methods)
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

/*
three shapes of return directives:
1) redirect code (301, 302, 303, 307, 308) + target address
- set the code, put address into location header, code message in body (nginx behavior)
2) any other code + text
- set the code, set "text/plain" as content-type header, add text as body
- NOT a redirect!
3) just a code
- send default response for that code
*/
static Response build_return_response(const Return &r)
{
	std::vector<std::size_t> redir_codes = { 301, 302, 303, 307, 308 };
	// shape 1) actual redirect code + destination
	if (vector_contains(redir_codes, r.code) && !r.target.empty())
	{
		Response res(r.code);
		res.addHeader("content-type", "text/plain");
		res.addHeader("location", r.target);
		std::string body = std::to_string(r.code) + " " + get_status_text(r.code);
		res.setBody(body);
		return (res);
	}
	// shape 2) non-redirect code + text
	else if (!r.target.empty())
	{
		Response res(r.code);
		res.addHeader("content-type", "text/plain"); // text/plain: browsers show it as text in the tab
		res.setBody(r.target);
		return (res);
	}
	// shape 3) fallthrough
	return (build_default_response(r.code));
}

static Response apply_error_page(Response response, const ServerConfig &server_config, const std::map<std::size_t, std::string> &error_pages)
{
	// step 0) status code requires bodyless Response? return as is
	if (is_bodyless(response.statusCode()))
		return (response);

	// step 1) check if provided error page map even has the relevant status code
	if (error_pages.find(response.statusCode()) == error_pages.end())
		return (response);

	// step 2) store and verify error page path
	std::string error_page = error_pages.at(response.statusCode()); // error page found and saved
	const LocationConfig &error_page_location = server_config.findLocation(error_page); // need location of error page file since it most likely differs from location we came from
	std::string disk_path = resolve_to_disk_path(error_page, error_page_location);
	DiskPathTarget target = identify_disk_path_target(disk_path);
	if (target != IS_FILE)
		return (response); // return unchanged since promised error_page is missing or invalid for usage

	// step 3) read error page file as if for a GET file request and store in temp Response
	Response temp = build_file_response(disk_path);
	if (temp.statusCode() != 200) // something went wrong during file reading
		return (response);

	// step 4) put temp's body into original Response
	response.setBody(temp.body());
	response.addHeader("content-type", get_content_type(disk_path)); // potentially overwrites original header if "content-type" was already set
	return (response);
}

std::variant<Response, CgiOrder> route_request(const HttpRequest &req, const ListenAddress &addr, const Config &config)
{
	std::variant<Response, CgiOrder> result = Response(200); // to be returned

	// STEP 1) find relevant server
	const ServerConfig &server_config = config.selectServer(addr, req.get_header("Host"));

	// STEP 2) find relevant location
	const LocationConfig &location_config = server_config.findLocation(req.get_path());

	// STEP 3) handle potential return directive
	// handle server's or location's return? server's return directive takes precedence
	bool server_return = server_config.returnDirective().has_value();
	// use server's or location's return directive (std::optional)
	const std::optional<Return> &return_directive = (server_return ? server_config.returnDirective() : location_config.returnDirective());
	// use server's or location's error pages map (potentially empty)
	const auto &error_pages = (server_return ? server_config.errorPages() : location_config.errorPages());
	if (return_directive.has_value()) // return even necessary?
	{
		result = build_return_response(return_directive.value());
		if (return_directive->target.empty()) // no text = status code only = error page treatment necessary (nginx behavior)
			result = apply_error_page(std::get<Response>(result), server_config, error_pages);
		return (result);
	}

	// STEP 4) handle request's method
	// allowed!
	if (location_config.allowedMethods().count(req.get_method()) != 0)
	{
		std::optional<std::variant<Response, CgiOrder>> cgi_detector = find_cgi_order(req.get_path(), location_config);
		if (cgi_detector.has_value()) // = this is a CGI request!
			result = cgi_detector.value();
		else if (req.get_method() == "GET")
			result = handle_get(req, server_config, location_config);
		else if (req.get_method() == "DELETE")
			result = handle_delete(req, location_config);
		// TODO: handle other methods!
		else
			result = build_default_response(501); // "Not Implemented"
	}
	// not allowed!
	else
	{
		result = build_default_response(405); // "Method Not Allowed"
		// NOTE: usually, the error code and msg are enough for error responses; 405 is a special case: HTTP requires an Allow header to go with it
		std::get<Response>(result).addHeader("allow", build_method_header_value(location_config.allowedMethods()));
	}

	// STEP 5) potentially apply error page for Response
	if (std::holds_alternative<Response>(result)) // is Response?
		return (apply_error_page(std::get<Response>(result), server_config, location_config.errorPages())); // replace with error page if relevant
	return (result); // must be a CgiOrder
}
