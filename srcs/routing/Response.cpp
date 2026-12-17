#include "Response.hpp"
#include "utils.hpp"

#include <cstddef>
#include <map>
#include <string>

static const std::map<std::size_t, std::string> CODE_CATALOGUE = {
	{ 200, "OK" },
	{ 201, "Created" },
	{ 204, "No Content" },
	{ 301, "Moved Permanently" },
	{ 302, "Found" },
	{ 303, "See Other" },
	{ 304, "Not Modified" },
	{ 307, "Temporary Redirect" },
	{ 308, "Permanent Redirect" },
	{ 400, "Bad Request" },
	{ 403, "Forbidden" },
	{ 404, "Not Found" },
	{ 405, "Method Not Allowed" },
	{ 408, "Request Timeout" },
	{ 413, "Content Too Large" },
	{ 414, "URI Too Long" },
	{ 418, "I'm a teapot" },
	{ 422, "Unprocessable Entity" },
	{ 431, "Request Header Fields Too Large" },
	{ 500, "Internal Server Error" },
	{ 501, "Not Implemented" },
	{ 502, "Bad Gateway" },
	{ 504, "Gateway Timeout" },
	{ 505, "HTTP Version Not Supported" }
};

// _headers and _body start empty (std::map and std::string construct themselves empty)
Response::Response(std::size_t status_code) : _statusCode(status_code), _closeConnection(false)
{
}

std::string Response::toString() const
{
	// for format, see Response.hpp

	std::string str = "HTTP/1.0 ";
	// add code and code text
	str += std::to_string(_statusCode) + " " + get_status_text(_statusCode) + "\r\n";
	// headers
	for (const std::pair<const std::string, std::string> &h : _headers)
	{
		// some headers may submit their own "content-length" line; those must be filtered out here
		// same goes for "connection:" lines
		std::string header_name = h.first; // guaranteed to be lowercase'd by Request builder
		if (header_name != "content-length" && header_name != "connection")
			str += h.first + ": " + h.second + "\r\n";
	}
	// body size
	if (!is_bodyless(_statusCode)) // Responses with no bodies are not expected to have content-length headers
		str += "content-length: " + std::to_string(_body.size()) + "\r\n";
	// TODO: implement special behavior for "304 Not Modified" Responses (include content-length header informing about size of targeted file)
	// close connection?
	if (_closeConnection)
		str += "connection: close\r\n";
	// empty line
	str += "\r\n";
	// body
	str += _body;

	return (str);
}

// setters
void Response::setStatusCode(std::size_t status_code)
{
	_statusCode = status_code;
}

// a header with an already stored name overwrites the old value
// new headers are simply added
void Response::addHeader(const std::string &name, const std::string &value)
{
	_headers[tolower_string(name)] = value;
}

// replaces all stored headers
void Response::setHeaders(const std::map<std::string, std::string> &headers)
{
	_headers.clear();
	for (const auto &p : headers)
		addHeader(p.first, p.second); // .first is guaranteed to be lowercaed by Request builder
}

void Response::setBody(const std::string &body)
{
	_body = body;
}

void Response::setCloseConnection(bool close_connection)
{
	_closeConnection = close_connection;
}

// getters
std::size_t Response::statusCode() const
{
	return (_statusCode);
}

const std::map<std::string, std::string> &Response::headers() const
{
	return (_headers);
}

const std::string &Response::body() const
{
	return (_body);
}

bool Response::closeConnection() const
{
	return (_closeConnection);
}

// free functions
std::string get_status_text(std::size_t status_code)
{
	auto found = CODE_CATALOGUE.find(status_code);

	// code found in catalogue -> return associated text
	if (found != CODE_CATALOGUE.end())
		return (found->second);

	// TODO: agree on proper message for other HTTP response status codes
	switch (status_code / 100)
	{
		case (1):
			return ("information");
		case (2):
			return ("success");
		case (3):
			return ("redirect"); // NOTE: not all 3xx are redirect
		case (4):
			return ("client error");
		case (5):
			return ("server error");
		default:
			return ("unknown code");
	}
}

// "204 No Content", "304 Not Modified" and 1xx Responses need empty bodies
bool is_bodyless(std::size_t code)
{
	return (code == 204 || code == 304 || (code / 100 == 1));
}
