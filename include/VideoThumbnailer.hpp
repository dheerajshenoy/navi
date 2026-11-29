#pragma once
#include <QImage>
#include <QByteArray>

QImage
videoThumbnail(const QByteArray &path, int targetWidth = 256);
