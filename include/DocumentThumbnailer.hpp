#pragma once

#include <QImage>

// `encrypted` (optional) is set when the document needs a password to open.
QImage
documentThumbnail(const QString &path, int targetSize = 256,
                  bool *encrypted = nullptr);
