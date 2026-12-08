#include "handle_delete.hpp"
#include "LocationConfig.hpp"
#include "Request.hpp"
#include "Response.hpp"
#include "default_response.hpp"
#include "handle_helpers.hpp"

#include <filesystem>
#include <system_error>

static Response build_delete_file_response(const std::string &disk_path)
{
	std::error_code ec;
	std::filesystem::remove(disk_path, ec); // just try to delete and see what happened in error code
	if (ec.value() == 204)
		return (build_default_response(204)); // "No Content" == GREAT SUCCESS
	if (ec.value() == 403)
		return (build_default_response(403)); // "Forbidden"
	return (build_default_response(500));	// "Internal Server Error" for all other errors 
	// note: std::error_code does not otherwise adhere to HTTP status codes, so just returning build_default_resonse(ec) doesn't work ( :( )
}

Response handle_delete(const HttpRequest &req, const LocationConfig &location_config)
{
	std::string disk_path = resolve_to_disk_path(req.get_path(), location_config);
	DiskPathTarget target_type = identify_disk_path_target(disk_path);
	if (target_type == NOT_FOUND)
		return (build_default_response(404));
	if (target_type == NO_PERM)
		return (build_default_response(403));
	if (target_type == OTHER_ERR)
		return (build_default_response(500));
	if (target_type == IS_FILE)
		return (build_delete_file_response(disk_path));
	if (target_type == IS_DIR)
		return (build_default_response(403)); // "Forbidden", deleting folders is not allowed; nginx-derivation, see README for reasoning

	return (build_default_response(404)); // "Not Found", nginx behavior for DiskPathTarget::IS_OTHER (only possibility left)
}
