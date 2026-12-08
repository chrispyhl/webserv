#include "default_response.hpp"
#include "Response.hpp"

#include <cstddef>
#include <string>

Response build_default_response(std::size_t code)
{
	Response response(code);

	if (!is_bodyless(code))
	{
		response.addHeader("content-type", "text/html");
		std::string title_text = std::to_string(code) + " " + get_status_text(code);

		// title = text in browser tab
		// h1 = big heading
		// html, head, body = frames required for every page
		// browsers don't care about line breaks; \n just for tidy curl output
		std::string body = "<html><head><title>\n";
		body += title_text + "\n";
		body += "</title></head><body><h1>\n";
		body += title_text + "\n";
		body += "</h1></body></html>\n";

		response.setBody(body);
	}

	return (response);
}
