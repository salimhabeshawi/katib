#pragma once
#include <QString>

// The language of the interface: English, or Arabic with everything mirrored.
namespace Language {
// "en", "ar", or empty to follow the system. Returns true if it changed.
bool apply(const QString &choice);
QString arabic(const QString &english); // empty if there is none
}
