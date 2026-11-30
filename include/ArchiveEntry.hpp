#pragma once

#include <QString>

struct ArchiveEntry
{
    QString path; // "dir/sub/file.txt", as stored in the archive
    int64_t size = 0;
    bool isDir   = false;
};
