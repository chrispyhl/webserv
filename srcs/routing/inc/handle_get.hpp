#pragma once

#include "Response.hpp"
#include "Request.hpp"
#include "LocationConfig.hpp"

Response handle_get(const HttpRequest &req, const LocationConfig &location_config);
