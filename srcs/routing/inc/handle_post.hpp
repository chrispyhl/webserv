#pragma once

#include "LocationConfig.hpp"
#include "Request.hpp"
#include "Response.hpp"

#include <map>
#include <string>

Response handle_post(const HttpRequest &req, const LocationConfig &location_config);
