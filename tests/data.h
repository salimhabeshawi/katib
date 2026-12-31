#pragma once
#include <QString>

// The folder with this file. Elsewhere than where it was built, KATIB_SOURCE says where the source is.
inline QString testFolder()
{
    const QString source = qEnvironmentVariable("KATIB_SOURCE");
    return source.isEmpty() ? QStringLiteral(TEST_DATA) : source + QStringLiteral("/tests");
}
