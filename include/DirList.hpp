#pragma once

#include "Entry.hpp"

#include <QString>
#include <dirent.h>
#include <sys/stat.h>
#include <utility>
#include <vector>

// Names and types of the entries in `path`, in directory order (unsorted).
// Links are followed, so a link to a folder is reported as a folder; broken
// links keep DT_LNK. Unreadable directories give an empty list.
inline std::vector<Entry>
listDir(const QString &path)
{
    std::vector<Entry> entries;

    DIR *d = ::opendir(path.toLocal8Bit().constData());
    if (!d)
        return entries;

    const int dfd = ::dirfd(d);
    while (dirent *de = ::readdir(d))
    {
        const char *n = de->d_name;
        if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0)))
            continue;

        Entry e;
        e.name = QString::fromLocal8Bit(n);
        e.type = de->d_type;

        // Links and filesystems without d_type: ask stat, which follows
        // links, so a link to a folder is a folder
        if (e.type == DT_UNKNOWN || e.type == DT_LNK)
        {
            struct stat st;
            if (::fstatat(dfd, n, &st, 0) == 0)
                e.type = S_ISDIR(st.st_mode) ? DT_DIR : DT_REG;
            // broken link: leave DT_LNK / DT_UNKNOWN
        }
        entries.push_back(std::move(e));
    }
    ::closedir(d);
    return entries;
}
