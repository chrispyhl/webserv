#pragma once

#include <string>

// for use in route_request() as part of interface with execution part of program
// a CGI Order exists when routing found a script that actually exists AND whose method is allowed (otherwise, 40x errors responses are returned)
// SUBJECT REQUIREMENT: the receiver switches into the script's folder (chdir) before starting the script, so relative paths inside the script work
struct CgiOrder
{
		// script_path is made absolute with std::filesystem::absolute(); interpreter is absolute because the config parser enforces it
		std::string interpreter; // .empty() means: "execute script directly"; otherwise contains the desired interpreter as absolute path
		std::string script_path; // absolute path to script on disk (example: "/home/[...]/webserv/www/cgi/example.py")
		std::string script_name; // request path of the script (example: "/cgi-bin/example.py"); becomes env var SCRIPT_NAME
		std::string path_info; // contains what comes after the script; usage depends on what script does with it; often empty; becomes env var PATH_INFO (example: Request "GET /cgi-bin/library.py/books/lotr" has the path_info "/books/lotr" which the library.py does something with)
};
