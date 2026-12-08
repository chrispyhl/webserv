#pragma once

#include "LocationConfig.hpp"
#include "Request.hpp"
#include "Response.hpp"

Response handle_delete(const HttpRequest &req, const LocationConfig &location_config);
