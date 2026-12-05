#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

// Owns the list of bookmarked paths and persists them as a JSON array of
// strings. Emits changed() whenever the list is modified.
class BookmarkManager : public QObject
{
    Q_OBJECT
public:
    explicit BookmarkManager(QObject *parent = nullptr);

    bool load(const QString &filename);
    bool save(const QString &filename) const;

    void addBookmark(const QString &path);
    void removeBookmark(const QString &path);
    bool isBookmarked(const QString &path) const;

    const QStringList &bookmarks() const
    {
        return m_bookmarks;
    }

signals:
    void changed();

private:
    QStringList m_bookmarks;
};
