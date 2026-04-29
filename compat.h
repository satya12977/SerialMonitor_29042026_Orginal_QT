#ifndef COMPAT_H
#define COMPAT_H

#include <QtGlobal>

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    #define SKIP_EMPTY_PARTS Qt::SkipEmptyParts
    #define KEEP_EMPTY_PARTS Qt::KeepEmptyParts
#else
    #define SKIP_EMPTY_PARTS QString::SkipEmptyParts
    #define KEEP_EMPTY_PARTS QString::KeepEmptyParts
#endif

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    #define QT_ENDL Qt::endl
#else
    #define QT_ENDL endl
#endif

#endif // COMPAT_H
