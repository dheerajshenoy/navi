// VideoThumbnailer.hpp
#pragma once
#include <QImage>
#include <QString>

QImage
videoThumbnail(const QString &path, int targetWidth = 256);
