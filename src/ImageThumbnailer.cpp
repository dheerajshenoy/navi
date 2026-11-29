// ImageThumbnailer.cpp
#include "ImageThumbnailer.hpp"

#include <Magick++.h>
#include <QDebug>
#include <QFile>

QImage
imageThumbnail(const QString &path, int targetSize)
{
    try
    {
        Magick::Image img;

        // Only the first frame (GIF, multi-page TIFF, PDF, ...)
        img.subImage(0);
        img.subRange(1);

        // Let the JPEG decoder decode at reduced size (big speedup)
        const std::string hint = std::to_string(targetSize * 2) + "x"
                                 + std::to_string(targetSize * 2);
        img.defineValue("jpeg", "size", hint);

        img.read(std::string(QFile::encodeName(path).constData()));

        img.autoOrient(); // respect EXIF rotation

        Magick::Geometry geo(targetSize, targetSize);
        geo.greater(true);  // only shrink, never upscale
        img.thumbnail(geo); // keeps aspect, strips metadata

        const size_t w = img.columns(), h = img.rows();
        QImage out(int(w), int(h), QImage::Format_RGBA8888);
        img.write(0, 0, w, h, "RGBA", Magick::CharPixel, out.bits());
        return out;
    }
    catch (const Magick::Exception &e)
    {
        qWarning() << "ImageMagick:" << e.what();
        return {};
    }
}
