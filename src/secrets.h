#pragma once

#include <QByteArray>
#include <QRandomGenerator>

// What the servers make their tokens with and check them by.
namespace Secrets {

// Random bytes from the system's generator; count is a multiple of four.
inline QByteArray randomBytes(int count) {
    QByteArray out(count, '\0');
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(out.data()), count / 4);
    return out;
}

// Compares without stopping at the first difference, so how long it takes
// says nothing about how much of a token was right.
inline bool sameBytes(const QByteArray &a, const QByteArray &b) {
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    return diff == 0;
}

}
