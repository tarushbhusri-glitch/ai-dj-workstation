#pragma once
#include <string_view>
#include <vector>

namespace aidj::data::schema
{
/** Migration i upgrades the schema from version i to i + 1. */
const std::vector<std::string_view>& migrations();
} // namespace aidj::data::schema
