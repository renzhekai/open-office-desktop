#pragma once

#include "office_engine.h"

namespace openoffice {

// Versioned factory, same Qt/MSVC build on both sides. No SDK objects cross this boundary.
class NativeBackend : public OfficeEngine {
public:
    using OfficeEngine::OfficeEngine;
    virtual EngineResult initializeNative(const QString& runtime, const QString& profile,
                                          int argc, char** argv) = 0;
    virtual int subprocessResult(bool& used) const = 0;
    virtual void shutdownNative() = 0;
};

using CreateNativeBackend = NativeBackend* (*)();
// The plugin answers which interface it was built with; OPEN_OFFICE_ENGINE_INTERFACE is a hash of
// this header and office_engine.h (CMakeLists.txt). A program and a plugin from different builds
// would call each other's wrong functions, so they refuse to work together (AR-08).
using NativeBackendInterface = const char* (*)();

inline QString blankSeed(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Text: return QStringLiteral("converter/empty/zh-CN/new.docx");
    case DocumentKind::Spreadsheet: return QStringLiteral("converter/empty/zh-CN/new.xlsx");
    case DocumentKind::Presentation: return QStringLiteral("converter/empty/zh-CN/new.pptx");
    default: return {};
    }
}

} // namespace openoffice
