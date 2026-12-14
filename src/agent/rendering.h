/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QMap>

/** @brief Draws a part of a project for an agent, which takes pictures but no video and no sound. The frames come first,
    four in a row, and below them the loudness of the finished sound from -60 to 0 dB. A red line marks each cut.
    @param project The project as MLT XML
    @param frames The frames to show
    @param cuts The positions where a clip starts or ends
 */
QImage pictureOfRange(const QByteArray &project, int from, int to, const QList<int> &frames, const QList<int> &cuts);

/** @brief Writes the finished sound of a part of a project to the WAV file @p path, as speech recognition takes it:
    one channel, 16000 samples per second. Returns the samples, or nothing when it fails. */
QList<qint16> soundOfRange(const QByteArray &project, int from, int to, const QString &path);
