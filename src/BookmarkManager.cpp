#include "BookmarkManager.hpp"

#include "nlohmann/json.hpp"

#include <QDir>
#include <QFileInfo>
#include <fstream>

BookmarkManager::BookmarkManager(QObject *parent) : QObject(parent) {}

void
BookmarkManager::addBookmark(const QString &path)
{
    if (path.isEmpty() || m_bookmarks.contains(path))
        return;
    m_bookmarks.push_back(path);
    emit changed();
}

void
BookmarkManager::removeBookmark(const QString &path)
{
    if (m_bookmarks.removeAll(path) > 0)
        emit changed();
}

bool
BookmarkManager::isBookmarked(const QString &path) const
{
    return m_bookmarks.contains(path);
}

bool
BookmarkManager::load(const QString &filename)
{
    std::ifstream file(filename.toStdString());
    if (!file.is_open())
        return false; // no bookmarks saved yet

    nlohmann::json obj = nlohmann::json::parse(file, nullptr, false);
    if (obj.is_discarded() || !obj.is_array())
        return false;

    m_bookmarks.clear();
    for (const auto &item : obj)
    {
        if (!item.is_string())
            continue;
        const QString path = QString::fromStdString(item.get<std::string>());
        if (!path.isEmpty() && !m_bookmarks.contains(path))
            m_bookmarks.push_back(path);
    }
    emit changed();
    return true;
}

bool
BookmarkManager::save(const QString &filename) const
{
    QDir().mkpath(QFileInfo(filename).absolutePath());

    nlohmann::json obj = nlohmann::json::array();
    for (const QString &bookmark : m_bookmarks)
        obj.push_back(bookmark.toStdString());

    std::ofstream file(filename.toStdString());
    if (!file.is_open())
        return false;
    file << obj.dump(4);
    return file.good();
}
