#include "location_directives.hpp"
#include "ConfigError.hpp"
#include "directive_checks.hpp"
#include "utils.hpp"

#include <filesystem> // for interpreter verification stuff
#include <iostream>
#include <string>
#include <system_error> // for std::error_code
#include <unistd.h> // for access() (allowed by subject)
#include <utility> // for std::pair
#include <vector>

namespace config
{

static const std::vector<std::string> SUPPORTED_METHODS = { "GET", "POST", "DELETE" };

std::set<std::string> parse_allowed_methods(const Directive &d)
{
	check_for_illegal_block(d);
	if (d.args.size() == 0)
		invalid_args_size_throw(d);

	std::set<std::string> allowed_methods;

	for (const std::string &arg : d.args)
	{
		if (!vector_contains(SUPPORTED_METHODS, arg))
			throw ConfigError("invalid method \"" + arg + "\"", d.line);
		// values already in set are ignored
		allowed_methods.insert(arg);
	}

	return (allowed_methods);
}

std::string parse_upload_directory(const Directive &d)
{
	check_for_illegal_block(d);
	if (d.args.size() != 1)
		invalid_args_size_throw(d);

	return (trim_trailing_forward_slashes(d.args[0]));
}

std::pair<std::string, std::string> parse_cgi_handler_pair(const Directive &d)
{
	check_for_illegal_block(d);
	if (d.args.size() == 0 || d.args.size() > 2)
		invalid_args_size_throw(d);

	// extension check
	std::string extension = d.args[0];
	// fail cases: just one char, doesn't start with dot, contains '/'
	if (extension.size() < 2 || extension[0] != '.' || extension.find('/') != std::string::npos)
		throw ConfigError("invalid cgi extension \"" + extension + "\"", d.line);

	std::string interpreter = "";
	if (d.args.size() == 2)
	{
		interpreter = d.args[1];
		// throw if interpreter path is not absolute (CgiOrder promises an absolute interpreter)
		if (interpreter[0] != '/')
			throw ConfigError("cgi interpreter \"" + interpreter + "\" in \"cgi\" directive is invalid, it must be an absolute path (start with \"/\")", d.line);
		// warn on stderr if it doesn't exist / isn't executable / any other issue
		std::error_code ec;
		std::filesystem::path path(interpreter); // specific version of interpreter path for ::status()
		std::filesystem::file_status status = std::filesystem::status(path, ec);
		std::filesystem::file_type status_type = status.type();
		if (status_type == std::filesystem::file_type::not_found)
			std::cerr << "warn: cgi interpreter \"" + interpreter + "\" in line " + std::to_string(d.line) + " not found\n";
		else if (status_type == std::filesystem::file_type::none)
			std::cerr << "warn: cgi interpreter \"" + interpreter + "\" in line " + std::to_string(d.line) + " inaccessible\n";
		else if (status_type != std::filesystem::file_type::regular)
			std::cerr << "warn: cgi interpreter \"" + interpreter + "\" in line " + std::to_string(d.line) + " is not a file\n";
		else if (access(interpreter.c_str(), X_OK) != 0)
			std::cerr << "warn: cgi interpreter \"" + interpreter + "\" in line " + std::to_string(d.line) + " can't be executed by webserv\n";
	}
	std::pair<std::string, std::string> pair = { extension, interpreter };
	return (pair);
}

}
