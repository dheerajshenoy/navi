#pragma once

#include <string>
#include <variant>

struct PathChanged
{
    std::string path;
};

// monostate: events without a payload.
using EventData = std::variant<std::monostate, PathChanged>;
