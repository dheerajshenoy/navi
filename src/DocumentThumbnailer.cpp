// DocumentThumbnailer.cpp
#include "DocumentThumbnailer.hpp"

#include <QDebug>
#include <QFile>
#include <algorithm>
#include <mupdf/fitz.h>

QImage
documentThumbnail(const QString &path, int targetSize, bool *encrypted)
{
    fz_context *ctx = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
    if (!ctx)
        return {};

    const QByteArray pathC = QFile::encodeName(path);

    fz_document *doc = nullptr;
    fz_page *page    = nullptr;
    fz_pixmap *pix   = nullptr;
    fz_var(doc);
    fz_var(page);
    fz_var(pix);

    fz_try(ctx)
    {
        fz_register_document_handlers(ctx);
        doc = fz_open_document(ctx, pathC.constData());

        if (fz_needs_password(ctx, doc))
        {
            if (encrypted)
                *encrypted = true;
            fz_throw(ctx, FZ_ERROR_GENERIC, "document is encrypted");
        }
        if (fz_count_pages(ctx, doc) < 1)
            fz_throw(ctx, FZ_ERROR_GENERIC, "document has no pages");

        page = fz_load_page(ctx, doc, 0);

        const fz_rect b = fz_bound_page(ctx, page);
        const float pw  = b.x1 - b.x0;
        const float ph  = b.y1 - b.y0;
        if (pw <= 0 || ph <= 0)
            fz_throw(ctx, FZ_ERROR_GENERIC, "empty page");

        const float scale = targetSize / std::max(pw, ph);
        pix = fz_new_pixmap_from_page(ctx, page, fz_scale(scale, scale),
                                      fz_device_rgb(ctx), 0 /* no alpha */);
    }
    fz_always(ctx)
    {
        fz_drop_page(ctx, page);
        fz_drop_document(ctx, doc);
    }
    fz_catch(ctx)
    {
        // Since MuPDF 1.26 a caught error must be reported or ignored,
        // otherwise it is flagged as "UNHANDLED EXCEPTION" later on.
        // An encrypted document is an expected case, so don't warn for it.
        if (!(encrypted && *encrypted))
            qWarning() << "MuPDF:" << path << fz_caught_message(ctx);
        fz_ignore_error(ctx);
        pix = nullptr;
    }

    QImage result;
    if (pix)
    {
        // Wrap MuPDF's buffer, then deep-copy before freeing it
        result = QImage(fz_pixmap_samples(ctx, pix), fz_pixmap_width(ctx, pix),
                        fz_pixmap_height(ctx, pix),
                        int(fz_pixmap_stride(ctx, pix)), QImage::Format_RGB888)
                     .copy();
        fz_drop_pixmap(ctx, pix);
    }

    fz_drop_context(ctx);
    return result;
}
