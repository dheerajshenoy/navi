#include "ImageThumbnailer.hpp"

#include <Magick++.h>
#include <QDebug>

namespace
{
bool
isSvgFile(const QString &path)
{
    return path.endsWith(".svg", Qt::CaseInsensitive)
           || path.endsWith(".svgz", Qt::CaseInsensitive);
}
} // namespace

QImage
imageThumbnail(const QString &path, int targetSize)
{
    try
    {
        std::string file = path.toLocal8Bit().constData();

        Magick::Image img;
        // Only the first frame (GIF, multi-page TIFF, PDF, ...)
        img.subImage(0);
        img.subRange(1);

        if (isSvgFile(path))
        {
            // A plain "svg:" read can go through an external delegate
            // (inkscape, about a second just to start), so name the librsvg
            // coder explicitly. A vector image is rasterised at whatever
            // density it is given, so ask for the target size up front
            // instead of shrinking a huge render afterwards.
            file = "rsvg:" + file;

            Magick::Image probe;
            probe.ping(file);
            if (probe.columns() > 0 && probe.rows() > 0)
            {
                const double scale = double(targetSize)
                                     / std::max(probe.columns(), probe.rows());
                const double dpi
                    = 96.0 * scale; // librsvg renders at 96 dpi by default
                img.density(Magick::Point(dpi, dpi));
            }
        }
        else
        {
            // Let the JPEG decoder decode at reduced size (big speedup)
            const std::string hint = std::to_string(targetSize * 2) + "x"
                                     + std::to_string(targetSize * 2);
            img.defineValue("jpeg", "size", hint);
        }

        img.read(file);
        img.autoOrient();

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
