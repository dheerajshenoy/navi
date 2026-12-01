#include "FileOps.hpp"

#include "UniqueFd.hpp"

#include <QByteArray>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fileops
{
namespace
{
// Plain read/write copy, continuing from the current file offsets
bool
copy_read_write(int src, int dst, off_t done, off_t total,
                const Progress &on_progress)
{
    std::vector<char> buf(1 << 20); // 1 MiB
    while (done < total)
    {
        const ssize_t n = ::read(src, buf.data(), buf.size());
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            break; // source shrank / EOF

        for (ssize_t off = 0; off < n;)
        {
            const ssize_t w = ::write(dst, buf.data() + off, size_t(n - off));
            if (w < 0)
            {
                if (errno == EINTR)
                    continue;
                return false;
            }
            off += w;
        }
        done += n;
        if (!on_progress(done, total))
        {
            errno = ECANCELED;
            return false;
        }
    }
    return done == total;
}

bool
copy_with_progress(int src, int dst, off_t total, const Progress &on_progress)
{
    constexpr size_t CHUNK = 16 * 1024 * 1024; // 16 MiB
    off_t done             = 0;
    while (done < total)
    {
        size_t want = std::min<off_t>(CHUNK, total - done);
        ssize_t n   = copy_file_range(src, nullptr, dst, nullptr, want, 0);
        if (n < 0)
        {
            // Not supported for this pair of files (old kernel, other
            // filesystem, /proc, ...): finish with plain read/write
            if (errno == EXDEV || errno == ENOSYS || errno == EINVAL
                || errno == EOPNOTSUPP || errno == EPERM)
                return copy_read_write(src, dst, done, total, on_progress);
            return false;
        }
        if (n == 0)
            break; // source shrank / EOF
        done += n;
        if (!on_progress(done, total))
        {
            errno = ECANCELED;
            return false;
        }
    }
    return done == total;
}
} // namespace

QString
errnoString(int e)
{
    return QString::fromLocal8Bit(std::strerror(e));
}

QString
baseName(const QString &path)
{
    return path.mid(path.lastIndexOf('/') + 1);
}

QString
dirName(const QString &path)
{
    const int slash = path.lastIndexOf('/');
    return slash <= 0 ? QStringLiteral("/") : path.left(slash);
}

// "foo.txt" -> "foo (1).txt", "foo (2).txt", ... first name that is free
QString
uniqueName(const QString &path)
{
    const QString name = baseName(path);
    const int dot      = name.lastIndexOf('.');
    const QString stem = dot > 0 ? name.left(dot) : name;
    const QString ext  = dot > 0 ? name.mid(dot) : QString();
    const QString dir  = dirName(path);

    for (int i = 1; i < 100000; ++i)
    {
        const QString candidate
            = QStringLiteral("%1/%2 (%3)%4").arg(dir, stem).arg(i).arg(ext);
        struct stat st{};
        if (::lstat(candidate.toLocal8Bit().constData(), &st) < 0)
            return candidate;
    }
    return path;
}

bool
isSameFile(const QString &a, const QString &b)
{
    struct stat sa{}, sb{};
    return ::stat(a.toLocal8Bit().constData(), &sa) == 0
           && ::stat(b.toLocal8Bit().constData(), &sb) == 0
           && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

// Copies one regular file. On failure, sets `error`, removes any partial
// destination file and returns false.
bool
copyOneFile(const QString &srcPath, const QString &dstPath,
            const Progress &onProgress, OpError &error)
{
    const QByteArray srcC = srcPath.toLocal8Bit();
    const QByteArray dstC = dstPath.toLocal8Bit();

    UniqueFd src{::open(srcC.constData(), O_RDONLY | O_CLOEXEC)};
    if (!src)
    {
        error.err = errno;
        error.msg = errnoString(errno);
        return false;
    }

    struct stat st{};
    if (::fstat(src.get(), &st) < 0)
    {
        error.err = errno;
        error.msg = errnoString(errno);
        return false;
    }
    if (!S_ISREG(st.st_mode))
    {
        error.err = EINVAL;
        error.msg = "not a regular file (folders not supported yet)";
        return false;
    }

    UniqueFd dst{::open(dstC.constData(),
                        O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                        st.st_mode & 0777)};
    if (!dst)
    {
        error.err = errno;
        error.msg = errnoString(errno);
        return false;
    }

    // Reflink first (instant on Btrfs/XFS), else kernel copy with progress.
    bool ok        = ::ioctl(dst.get(), FICLONE, src.get()) == 0;
    int savedErrno = errno;
    if (!ok)
    {
        ok = copy_with_progress(src.get(), dst.get(), st.st_size, onProgress);
        savedErrno = errno;
    }

    if (::close(dst.release()) < 0 && ok)
    {
        ok         = false;
        savedErrno = errno;
    }

    if (!ok)
    {
        error.err = savedErrno;
        error.msg = errnoString(savedErrno);
        ::unlink(dstC.constData());
    }
    return ok;
}

bool
moveOneFile(const QString &srcPath, const QString &dstPath,
            const Progress &onProgress, OpError &error)
{
    const QByteArray srcC = srcPath.toLocal8Bit();
    const QByteArray dstC = dstPath.toLocal8Bit();

    // 1. Fast path: same filesystem → atomic rename, never overwrites
    if (::renameat2(AT_FDCWD, srcC.constData(), AT_FDCWD, dstC.constData(),
                    RENAME_NOREPLACE)
        == 0)
        return true;

    if (errno != EXDEV)
    {
        error.err = errno;
        error.msg = errnoString(errno);
        return false;
    }

    // 2. Different filesystem → copy, then remove the source
    if (!copyOneFile(srcPath, dstPath, onProgress, error))
        return false; // source untouched

    if (::unlink(srcC.constData()) < 0)
    {
        error.err = errno;
        error.msg = QStringLiteral("copied, but could not remove source: %1")
                        .arg(errnoString(errno));
        return false;
    }
    return true;
}

} // namespace fileops
