/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "rendering.h"
#include "core.h"
#include "doc/kthumb.h"

#include <QFile>
#include <QPainter>

#include <mlt++/MltConsumer.h>

#include <cmath>
#include <cstring>
#include <memory>

namespace {
const int columns = 4;
const int cellWidth = 392; // Four of them are as wide as a model sees a picture without scaling it down
const int soundHeight = 160;
const QColor cutColor(255, 90, 90);

/** @brief The loudness of the finished sound in dB, for each of @p count equal parts of the range */
QList<double> loudness(Mlt::Producer &producer, int from, int to, int count)
{
    QList<double> energy(count, 0.);
    QList<int> sizes(count, 0);
    producer.seek(from);
    for (int position = from; position < to; position++) {
        const std::unique_ptr<Mlt::Frame> frame(producer.get_frame()); // Moves on to the next one by itself
        mlt_audio_format format = mlt_audio_s16;
        int rate = 48000;
        int channels = 2;
        int samples = mlt_audio_calculate_frame_samples(float(producer.get_fps()), rate, position);
        const auto *sound = static_cast<const qint16 *>(frame->get_audio(format, rate, channels, samples));
        for (int i = 0; sound && i < samples * channels; i++) {
            const int part = int((position - from + double(i) / (samples * channels)) / (to - from) * count);
            energy[part] += std::pow(sound[i] / 32768., 2);
            sizes[part]++;
        }
    }
    for (int part = 0; part < count; part++) {
        energy[part] = 10 * std::log10(energy[part] / std::max(1, sizes[part]) + 1e-10);
    }
    return energy;
}
} // namespace

QImage pictureOfRange(const QByteArray &project, int from, int to, const QList<int> &frames, const QList<int> &cuts)
{
    Mlt::Producer producer(pCore->getProjectProfile(), "xml-string", project.constData());
    if (!producer.is_valid()) {
        return {};
    }
    const QSize size = pCore->getCurrentFrameSize();
    const QSize shown = pCore->getCurrentFrameDisplaySize();
    const int cellHeight = cellWidth * shown.height() / shown.width();
    const int rows = (int(frames.size()) + columns - 1) / columns;
    QImage picture(columns * cellWidth, rows * cellHeight + soundHeight, QImage::Format_RGB32);
    picture.fill(QColor(30, 30, 30));
    QPainter painter(&picture);
    QFont font = painter.font();
    font.setPixelSize(22);
    painter.setFont(font);
    const auto write = [&painter](const QPoint &corner, int number, const QColor &color) {
        const QString text = QStringLiteral(" %1 ").arg(number);
        const QRect area(corner, painter.fontMetrics().size(Qt::TextSingleLine, text));
        painter.fillRect(area, Qt::black);
        painter.setPen(color);
        painter.drawText(area, text);
    };
    for (int i = 0; i < frames.size(); i++) {
        const QRect cell(i % columns * cellWidth, i / columns * cellHeight, cellWidth, cellHeight);
        const QImage frame = KThumb::getFrame(producer, frames[i], size.width(), size.height(), shown.width());
        painter.drawImage(cell.topLeft(), frame.scaled(cell.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        write(cell.topLeft(), frames[i], cuts.contains(frames[i]) ? cutColor : Qt::white);
    }
    const QList<double> levels = loudness(producer, from, to, picture.width());
    painter.setPen(QColor(130, 200, 255));
    for (int x = 0; x < levels.size(); x++) {
        const int height = int(std::clamp((levels[x] + 60) / 60, 0., 1.) * soundHeight);
        if (height > 0) {
            painter.drawLine(x, picture.height() - height, x, picture.height() - 1);
        }
    }
    for (int cut : cuts) {
        const int x = int(double(cut - from) / (to - from) * picture.width());
        painter.fillRect(x, picture.height() - soundHeight, 2, soundHeight, cutColor);
        write({x + 2, picture.height() - soundHeight}, cut, cutColor);
    }
    return picture;
}

QList<qint16> soundOfRange(const QByteArray &project, int from, int to, const QString &path)
{
    Mlt::Producer producer(pCore->getProjectProfile(), "xml-string", project.constData());
    if (!producer.is_valid()) {
        return {};
    }
    producer.set_in_and_out(from, to - 1);
    Mlt::Consumer writer(pCore->getProjectProfile(), "avformat", path.toUtf8().constData());
    writer.set("f", "wav");
    writer.set("acodec", "pcm_s16le");
    writer.set("ar", 16000);
    writer.set("ac", 1);
    writer.set("vn", 1);
    writer.set("real_time", -1); // Skip nothing
    writer.set("terminate_on_pause", 1);
    writer.connect(producer);
    writer.run();
    writer.stop(); // Closing it while its other thread still finishes crashes MLT
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray wav = file.readAll();
    const qsizetype data = wav.indexOf("data") + 8; // After the name and the size of this section
    QList<qint16> samples(std::max<qsizetype>(0, (wav.size() - data) / 2));
    std::memcpy(samples.data(), wav.constData() + data, samples.size() * 2);
    return samples;
}
