#pragma once

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

namespace Util
{

// Human-readable file size, 1024-based: "0 B", "1.5 KiB", "12 MiB".
// Negative sizes (not loaded yet) give an empty string.
inline std::string
formatSize(int64_t bytes)
{
    if (bytes < 0)
        return {};

    char buf[32];
    if (bytes < 1024)
    {
        std::snprintf(buf, sizeof buf, "%lld B", (long long)bytes);
        return buf;
    }

    static constexpr const char *units[] = {"KiB", "MiB", "GiB", "TiB", "PiB"};
    double value                         = double(bytes);
    int unit                             = -1;
    while (value >= 1024.0 && unit < 4)
    {
        value /= 1024.0;
        ++unit;
    }
    // one decimal below 10, none above ("9.5 MiB", "12 MiB")
    std::snprintf(buf, sizeof buf, value < 10.0 ? "%.1f %s" : "%.0f %s", value,
                  units[unit]);
    return buf;
}

// Modification time (seconds since the epoch, i.e. st_mtime), local time,
// shorter the more recent it is:
//   today "14:05" | this year "Nov 3 14:05" | older "Nov 3 2024"
// Negative values (not loaded yet) give an empty string.
// `now` is a parameter only so tests can pin the date.
inline std::string
formatTime(int64_t secs, time_t now = std::time(nullptr))
{
    if (secs < 0)
        return {};

    const time_t t = time_t(secs);
    tm tm_t{}, tm_now{};
    if (!localtime_r(&t, &tm_t) || !localtime_r(&now, &tm_now))
        return {};

    const char *fmt;
    if (tm_t.tm_year == tm_now.tm_year && tm_t.tm_yday == tm_now.tm_yday)
        fmt = "%H:%M";
    else if (tm_t.tm_year == tm_now.tm_year)
        fmt = "%b %e %H:%M"; // %e: day padded with a space, "Nov  3"
    else
        fmt = "%b %e %Y";

    char buf[32];
    const size_t n = std::strftime(buf, sizeof buf, fmt, &tm_t);
    return std::string(buf, n);
}


} // namespace Util
