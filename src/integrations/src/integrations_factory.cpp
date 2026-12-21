#include "qucsse/integrations/file_browser_host.h"
#include "qucsse/integrations/text_editor_host.h"

#include "fallback_file_browser_host.h"
#include "fallback_text_editor_host.h"

#ifdef QUCSSE_HAVE_KF6
#include "kio_file_browser_host.h"
#include "ktexteditor_host.h"
#endif

namespace qucsse::integrations {

ITextEditorHost *createTextEditorHost(QWidget *parentWidget, QObject *parent) {
#ifdef QUCSSE_HAVE_KF6
    if (auto *kateHost = KTextEditorHost::tryCreate(parentWidget, parent)) {
        return kateHost;
    }
#endif
    return new FallbackTextEditorHost(parentWidget, parent);
}

IFileBrowserHost *createFileBrowserHost(QWidget *parentWidget, QObject *parent) {
#ifdef QUCSSE_HAVE_KF6
    return new KioFileBrowserHost(parentWidget, parent);
#else
    return new FallbackFileBrowserHost(parentWidget, parent);
#endif
}

} // namespace qucsse::integrations
