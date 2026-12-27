#include "qucsse/integrations/file_browser_host.h"
#include "qucsse/integrations/syntax_highlight_service.h"
#include "qucsse/integrations/text_editor_host.h"

#include "fallback_file_browser_host.h"
#include "fallback_syntax_highlight_service.h"
#include "fallback_text_editor_host.h"

#ifdef QUCSSE_HAVE_KF6_TEXTEDITOR
#include "kate_syntax_highlight_service.h"
#include "ktexteditor_host.h"
#endif

#ifdef QUCSSE_HAVE_KF6_KIO
#include "kio_file_browser_host.h"
#endif

#include <QSettings>

namespace qucsse::integrations {

namespace {

QString g_preferredBackend;

QString normalizeBackend(const QString &backendId) {
    const QString key = backendId.trimmed().toLower();
    if (key == QStringLiteral("builtin") || key == QStringLiteral("kate") ||
        key == QStringLiteral("auto")) {
        return key;
    }
    return QStringLiteral("auto");
}

} // namespace

bool isKateEditorBackendAvailable() {
#ifdef QUCSSE_HAVE_KF6_TEXTEDITOR
    return true;
#else
    return false;
#endif
}

QString preferredTextEditorBackend() {
    if (g_preferredBackend.isEmpty()) {
        g_preferredBackend = normalizeBackend(
            QSettings().value(QStringLiteral("editor/backend"), QStringLiteral("auto")).toString());
    }
    return g_preferredBackend;
}

void setPreferredTextEditorBackend(const QString &backendId) {
    g_preferredBackend = normalizeBackend(backendId);
}

ITextEditorHost *createTextEditorHost(QWidget *parentWidget, QObject *parent) {
#ifdef QUCSSE_HAVE_KF6_TEXTEDITOR
    if (preferredTextEditorBackend() != QStringLiteral("builtin")) {
        if (auto *kateHost = KTextEditorHost::tryCreate(parentWidget, parent)) {
            return kateHost;
        }
    }
#endif
    return new FallbackTextEditorHost(parentWidget, parent);
}

IFileBrowserHost *createFileBrowserHost(QWidget *parentWidget, QObject *parent) {
#ifdef QUCSSE_HAVE_KF6_KIO
    return new KioFileBrowserHost(parentWidget, parent);
#else
    return new FallbackFileBrowserHost(parentWidget, parent);
#endif
}

ISyntaxHighlightService *createSyntaxHighlightService(QObject *parent) {
#ifdef QUCSSE_HAVE_KF6_TEXTEDITOR
    if (preferredTextEditorBackend() != QStringLiteral("builtin")) {
        return new KateSyntaxHighlightService(parent);
    }
#endif
    return new FallbackSyntaxHighlightService(parent);
}

} // namespace qucsse::integrations
