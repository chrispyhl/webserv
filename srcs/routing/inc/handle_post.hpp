#pragma once

#include "Request.hpp"
#include "LocationConfig.hpp"
#include "Response.hpp"

Response handle_post(const HttpRequest &req, const LocationConfig &location_config);
