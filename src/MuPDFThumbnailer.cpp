#ifdef NAVI_HAS_MUPDF
#include "MuPDFThumbnailer.hpp"
#include "DocumentPage.hpp"

#include <QDebug>
#include <algorithm>
#include <mupdf/fitz.h>

DocumentPage
MuPDFThumbnail(const QString &path, int targetSize, int pageNum)
{
    fz_context *ctx = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
    if (!ctx)
        return {};

    DocumentPage docpage;

    const QByteArray pathC = path.toLocal8Bit();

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
            fz_throw(ctx, FZ_ERROR_GENERIC, "document is encrypted");
        }

        int n = fz_count_pages(ctx, doc);
        if (n < 1)
            fz_throw(ctx, FZ_ERROR_GENERIC, "document has no pages");

        docpage.pageCount = n;

        page = fz_load_page(ctx, doc, pageNum);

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
        fz_ignore_error(ctx);
        pix = nullptr;
    }

    if (pix)
    {
        docpage.image
            = QImage(fz_pixmap_samples(ctx, pix), fz_pixmap_width(ctx, pix),
                     fz_pixmap_height(ctx, pix),
                     int(fz_pixmap_stride(ctx, pix)), QImage::Format_RGB888)
                  .copy();
        fz_drop_pixmap(ctx, pix);
    }

    fz_drop_context(ctx);
    return docpage;
}
#endif // NAVI_HAS_MUPDF
