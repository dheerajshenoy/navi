#pragma once

#include <QString>

struct Entry
{
    QString name;
    QByteArray raw; // exact bytes read from disk, used for every syscall
    uint8_t type  = 0;
    int64_t size  = -1;
    int64_t mtime = -1;
};
