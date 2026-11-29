#pragma once

#include <QString>

struct DocumentPage;

DocumentPage
DjVuThumbnail(const QString &path, int targetSize = 256, int pageNum = 0);

