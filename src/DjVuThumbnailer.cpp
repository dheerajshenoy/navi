#ifdef NAVI_HAS_DJVU
    #include "DjVuThumbnailer.hpp"

    #include "DocumentPage.hpp"

    #include <QDebug>
    #include <QFile>
    #include <algorithm>
    #include <libdjvu/ddjvuapi.h>
    #include <memory>

namespace
{
struct CtxFree
{
    void operator()(ddjvu_context_t *p) const
    {
        ddjvu_context_release(p);
    }
};
struct DocFree
{
    void operator()(ddjvu_document_t *p) const
    {
        ddjvu_document_release(p);
    }
};
struct PageFree
{
    void operator()(ddjvu_page_t *p) const
    {
        ddjvu_page_release(p);
    }
};
struct FmtFree
{
    void operator()(ddjvu_format_t *p) const
    {
        ddjvu_format_release(p);
    }
};

// Process DjVuLibre's message queue (optionally blocking until one arrives)
void
pumpMessages(ddjvu_context_t *ctx, bool wait)
{
    if (wait)
        ddjvu_message_wait(ctx);
    while (const ddjvu_message_t *msg = ddjvu_message_peek(ctx))
    {
        if (msg->m_any.tag == DDJVU_ERROR)
            qWarning() << "DjVu:" << msg->m_error.message;
        ddjvu_message_pop(ctx);
    }
}
} // namespace

DocumentPage
DjVuThumbnail(const QString &path, int targetSize, int pageNum)
{
    std::unique_ptr<ddjvu_context_t, CtxFree> ctx(ddjvu_context_create("navi"));
    if (!ctx)
        return {};

    // 1. Open document and wait until its structure is decoded
    std::unique_ptr<ddjvu_document_t, DocFree> doc(
        ddjvu_document_create_by_filename_utf8(ctx.get(),
                                               path.toUtf8().constData(),
                                               /*cache=*/0));
    if (!doc)
        return {};
    while (!ddjvu_document_decoding_done(doc.get()))
        pumpMessages(ctx.get(), true);
    int n = ddjvu_document_get_pagenum(doc.get());

    if (ddjvu_document_decoding_error(doc.get()) || n < 1)
        return {};

    DocumentPage docpage;
    docpage.pageCount = n;

    // 2. Load first page and wait until it's decoded
    std::unique_ptr<ddjvu_page_t, PageFree> page(ddjvu_page_create_by_pageno(
        doc.get(),
        std::clamp(pageNum, 0, ddjvu_document_get_pagenum(doc.get()) - 1)));
    if (!page)
        return {};
    while (!ddjvu_page_decoding_done(page.get()))
        pumpMessages(ctx.get(), true);
    if (ddjvu_page_decoding_error(page.get()))
        return {};

    // 3. Page size, accounting for rotation stored in the file
    int pw                          = ddjvu_page_get_width(page.get());
    int ph                          = ddjvu_page_get_height(page.get());
    const ddjvu_page_rotation_t rot = ddjvu_page_get_rotation(page.get());
    if (rot == DDJVU_ROTATE_90 || rot == DDJVU_ROTATE_270)
        std::swap(pw, ph);
    if (pw <= 0 || ph <= 0)
        return {};

    // 4. Fit into targetSize x targetSize, keep aspect ratio
    const double scale = double(targetSize) / std::max(pw, ph);
    const int tw       = std::max(1, int(pw * scale));
    const int th       = std::max(1, int(ph * scale));

    // 5. Render straight into a QImage (RGB24, top-to-bottom rows)
    std::unique_ptr<ddjvu_format_t, FmtFree> fmt(
        ddjvu_format_create(DDJVU_FORMAT_RGB24, 0, nullptr));
    ddjvu_format_set_row_order(fmt.get(), 1);
    ddjvu_format_set_y_direction(fmt.get(), 1);

    ddjvu_rect_t rect{0, 0, unsigned(tw), unsigned(th)};
    QImage img(tw, th, QImage::Format_RGB888);

    if (!ddjvu_page_render(page.get(), DDJVU_RENDER_COLOR, &rect, &rect,
                           fmt.get(), img.bytesPerLine(),
                           reinterpret_cast<char *>(img.bits())))
        return {};

    docpage.image = std::move(img);
    return docpage;
}
#endif // NAVI_HAS_DJVU
