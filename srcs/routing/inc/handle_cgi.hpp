#pragma once

#include "CgiOrder.hpp"
#include "LocationConfig.hpp"
#include "Response.hpp"

#include <string>
#include <optional>
#include <variant>

std::optional<std::variant<Response, CgiOrder>> find_cgi_order(const std::string &req_path, const LocationConfig &location_config);
