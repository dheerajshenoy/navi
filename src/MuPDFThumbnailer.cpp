#ifdef NAVI_HAS_MUPDF
    #include "MuPDFThumbnailer.hpp"

    #include "DocumentPage.hpp"

    #include <QDebug>
    #include <QFileInfo>
    #include <algorithm>
    #include <mupdf/fitz.h>

    #ifdef HAVE_LIBARCHIVE
        #include <archive.h>
        #include <archive_entry.h>
    #endif

namespace
{
    #ifdef HAVE_LIBARCHIVE
// Reads a RAR/7z comic archive with libarchive and repackages its files as an
// in-memory zip, which MuPDF's comic handler opens.
fz_buffer *
archiveToZip(fz_context *ctx, const char *path)
{
    struct archive *ar = archive_read_new();
    fz_buffer *zipbuf  = nullptr;
    fz_output *out     = nullptr;
    fz_zip_writer *zip = nullptr;

    fz_try(ctx)
    {
        archive_read_support_format_all(ar);
        archive_read_support_filter_all(ar);
        if (archive_read_open_filename(ar, path, 1 << 16) != ARCHIVE_OK)
            fz_throw(ctx, FZ_ERROR_FORMAT, "cannot read archive: %s",
                     archive_error_string(ar));

        zipbuf = fz_new_buffer(ctx, 1 << 20);
        out    = fz_new_output_with_buffer(ctx, zipbuf);
        zip    = fz_new_zip_writer_with_output(ctx, out);
        out    = nullptr; // owned by the zip writer now

        struct archive_entry *entry = nullptr;
        int r;
        while ((r = archive_read_next_header(ar, &entry)) == ARCHIVE_OK
               || r == ARCHIVE_WARN)
        {
            if (archive_entry_filetype(entry) != AE_IFREG)
                continue;
            const char *name = archive_entry_pathname(entry);
            if (!name || !*name)
                continue;

            fz_buffer *data = fz_new_buffer(ctx, 1 << 16);
            fz_try(ctx)
            {
                char block[1 << 16];
                la_ssize_t n;
                while ((n = archive_read_data(ar, block, sizeof block)) > 0)
                    fz_append_data(ctx, data, block, static_cast<size_t>(n));
                if (n < 0)
                    fz_throw(ctx, FZ_ERROR_FORMAT, "cannot read '%s': %s", name,
                             archive_error_string(ar));
                fz_write_zip_entry(ctx, zip, name, data, 0); // stored
            }
            fz_always(ctx) fz_drop_buffer(ctx, data);
            fz_catch(ctx) fz_rethrow(ctx);
        }
        if (r != ARCHIVE_EOF)
            fz_throw(ctx, FZ_ERROR_FORMAT, "cannot read archive: %s",
                     archive_error_string(ar));

        fz_close_zip_writer(ctx, zip);
    }
    fz_always(ctx)
    {
        fz_drop_zip_writer(ctx, zip);
        fz_drop_output(ctx, out);
        archive_read_free(ar);
    }
    fz_catch(ctx)
    {
        fz_drop_buffer(ctx, zipbuf);
        fz_rethrow(ctx);
    }
    return zipbuf;
}
    #endif

fz_document *
openDocument(fz_context *ctx, const char *path)
{
    const QString suffix
        = QFileInfo(QString::fromLocal8Bit(path)).suffix().toLower();
    if (suffix != "cbr" && suffix != "cb7")
        return fz_open_document(ctx, path);

    #ifdef HAVE_LIBARCHIVE
    fz_buffer *zipbuf = archiveToZip(ctx, path);
    fz_stream *stm    = nullptr;
    fz_document *doc  = nullptr;
    fz_try(ctx)
    {
        stm = fz_open_buffer(ctx, zipbuf);
        doc = fz_open_document_with_stream(ctx, "comic.cbz", stm);
    }
    fz_always(ctx)
    {
        fz_drop_stream(ctx, stm);
        fz_drop_buffer(ctx, zipbuf);
    }
    fz_catch(ctx) fz_rethrow(ctx);
    return doc;
    #else
    fz_throw(ctx, FZ_ERROR_UNSUPPORTED,
             "built without libarchive: no RAR/7z comic support");
    #endif
}
} // namespace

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
        doc = openDocument(ctx, pathC.constData());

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
        qWarning() << "MuPDF:" << path << fz_caught_message(ctx);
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
