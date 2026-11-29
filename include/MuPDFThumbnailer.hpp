// MuPDFThumbnailer.hpp
#pragma once

#include <QString>

struct DocumentPage;

DocumentPage
MuPDFThumbnail(const QString &path, int targetSize = 256, int pageNum = 0);
