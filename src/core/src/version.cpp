#include "qucsse/core/version.h"

namespace qucsse::core {

QString applicationName() {
    return QStringLiteral("Qucs-SE");
}

QString applicationVersion() {
    return QStringLiteral(QUCSSE_VERSION_STR);
}

} // namespace qucsse::core
