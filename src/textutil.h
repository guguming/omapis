#pragma once

#include <QString>

inline bool isCjkChar(QChar ch) {
    const ushort u = ch.unicode();
    return (u >= 0x3400 && u <= 0x4DBF)
        || (u >= 0x4E00 && u <= 0x9FFF)
        || (u >= 0xF900 && u <= 0xFAFF)
        || (u >= 0x3040 && u <= 0x30FF)
        || (u >= 0xAC00 && u <= 0xD7AF);
}

inline bool containsCjk(const QString &text) {
    for (QChar ch : text) {
        if (isCjkChar(ch))
            return true;
    }
    return false;
}
