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
#include "utils.hpp"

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

std::variant<Response, CgiOrder> route_request(const HttpRequest &req, const ListenAddress &addr, const Config &config)
{
	// find relevant server
	const ServerConfig &server_config = config.selectServer(addr, req.get_header("Host"));

	// server level return
	if (server_config.returnDirective().has_value())
		return (build_return_response(server_config.returnDirective().value()));

	// find relevant location
	const LocationConfig &location_config = server_config.findLocation(req.get_path());

	// location level return
	if (location_config.returnDirective().has_value())
		return (build_return_response(location_config.returnDirective().value()));

	// check method
	// allowed!
	if (location_config.allowedMethods().count(req.get_method()) != 0)
	{
		std::optional<std::variant<Response, CgiOrder>> cgi_detector = find_cgi_order(req.get_path(), location_config);
		if (cgi_detector.has_value()) // = this is a CGI request!
			return (cgi_detector.value());
		if (req.get_method() == "GET")
			return (handle_get(req, server_config, location_config));
		if (req.get_method() == "DELETE")
			return (handle_delete(req, location_config));

		// TODO: handle other methods!
		return (build_default_response(501)); // "Not Implemented"
	}
	// not allowed!
	else
	{
		Response res = build_default_response(405);
		// NOTE: usually, the error code and msg are enough for error responses; 405 is a special case: HTTP requires an Allow header to go with it
		res.addHeader("allow", build_method_header_value(location_config.allowedMethods()));
		return (res);
	}
}
