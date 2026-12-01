#pragma once

#include "OpError.hpp"

#include <QString>
#include <functional>
#include <sys/types.h>

// Blocking file operations on single files. No UI: safe on worker threads.
namespace fileops
{
// Called after each copied chunk; return false to abort the copy
using Progress = std::function<bool(off_t, off_t)>;

QString
errnoString(int e);
QString
baseName(const QString &path);
QString
dirName(const QString &path);

// "foo.txt" -> "foo (1).txt", "foo (2).txt", ... first name that is free
QString
uniqueName(const QString &path);
bool
isSameFile(const QString &a, const QString &b);

// Never overwrite: a name clash fails with err == EEXIST. An aborted copy
// fails with err == ECANCELED. A failed copy leaves no partial destination.
bool
copyOneFile(const QString &srcPath, const QString &dstPath,
            const Progress &onProgress, OpError &error);
bool
moveOneFile(const QString &srcPath, const QString &dstPath,
            const Progress &onProgress, OpError &error);
} // namespace fileops
