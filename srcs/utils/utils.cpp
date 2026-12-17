#include "utils.hpp"

#include <cctype>
#include <charconv>
#include <cstddef>
#include <stdexcept>

std::string tolower_string(const std::string &str)
{
	std::string lowered_string;

	for (char c : str)
		lowered_string += std::tolower(static_cast<unsigned char>(c));

	return (lowered_string);
}

bool isdigit_string(const std::string &str)
{
	if (str.empty())
		return (false);
	for (char c : str)
		if (!std::isdigit(static_cast<unsigned char>(c)))
			return (false);
	return (true);
}

// benefits of std::from_chars over std::stoi: parses directly into std::size_t, does not throw in case of conversion error or overflow and is stricter than std::stoi (doesn't accept +/- and doesn't just stop at non-digit)
std::size_t string_to_size_t(const std::string &str)
{
	// .data() from std::string returns a pointer to the first character
	const char *start = str.data();
	const char *end = str.data() + str.size();

	std::size_t result;

	// std::from_chars returns a custom feedback struct that contains an error code object and a pointer to the spot one past the last processed character
	std::from_chars_result from_chars_result;
	from_chars_result = std::from_chars(start, end, result);
	// only valid result: error code object is blank ({}) and the pointer points at the end of the digits; anything else = error
	if (from_chars_result.ec != std::errc { } || (from_chars_result.ptr != end))
		throw std::invalid_argument("string_to_size_t: not a valid number");

	return (result);
}

std::string trim_trailing_forward_slashes(const std::string &str)
{
	std::size_t until_slash = str.find_last_not_of('/');
	// edge case "/" or "/////[...]"
	// DO NOT CHANGE: returning "" can trip config parsing ("" can mean "feature is off", "/" cannot)
	if (until_slash == std::string::npos)
		return ("/");
	return (str.substr(0, until_slash + 1));
}

std::string trim_leading_trailing_chars(const std::string &str, const std::string &to_trim)
{
	std::size_t start_pos = str.find_first_not_of(to_trim);
	std::size_t end_pos = str.find_last_not_of(to_trim) + 1;
	if (start_pos == std::string::npos)
		return ("");
	return (str.substr(start_pos, end_pos - start_pos));
}
