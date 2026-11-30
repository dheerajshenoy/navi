#pragma once

#include "ArchiveEntry.hpp"

#include <vector>

struct ArchivePreview
{
    std::vector<ArchiveEntry> entries;
    bool truncated = false; // hit maxEntries
    QString error;          // empty on success
};
