#pragma once

#include <QString>

struct Entry
{
    QString name;
    uint8_t type = 0;  // DT_DIR, DT_REG, DT_LNK, DT_UNKNOWN (from readdir)
    int64_t size = -1; // -1 = not loaded yet (pass 2)
    qint64 mtime = -1; // -1 = not loaded yet (pass 2)
};
