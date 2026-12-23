#include "ThinkGearProtocol.h"
#include "CustomProtocolParser.h"

#include <QtEndian>
#include <cmath>
#include <cstring>

namespace DataProtocols {
namespace {
constexpr quint8 Sync = 0xaa;
constexpr quint8 ExtendedCode = 0x55;
constexpr int MaxPayload = 169;
constexpr quint8 Raw8 = 0x06;
constexpr quint8 Raw16 = 0x80;

quint8 byte(char value) { return static_cast<quint8>(value); }

quint8 payloadChecksum(const char *data, int size) {
    unsigned sum = 0;
    for (int i = 0; i < size; ++i) sum += byte(data[i]);
    return static_cast<quint8>(~sum);
}

struct PacketValues {
    QVector<double> rawSamples;
    std::array<double, TgChannelCount> metrics{};
    std::array<bool, TgChannelCount> seen{};

    void addMetric(int channel, double value) {
        metrics[channel] = value;
        seen[channel] = true;
    }
};

// Returns the payload offset of an invalid row, or -1. Changes are staged
// until all rows in the checked packet have been validated.
int decodeRows(const char *payload, int size, quint8 rawCode, PacketValues &packet) {
    for (int i = 0; i < size;) {
        const int row = i;
        while (i < size && byte(payload[i]) == ExtendedCode) ++i;
        const bool extended = i != row;
        if (i >= size) return row;
        const auto code = byte(payload[i++]);
        if (code == Sync || (code >= 0x80 && i >= size)) return row;
        const int length = code >= 0x80 ? byte(payload[i++]) : 1;
        if (length > size - i) return row;
        const char *value = payload + i;
        i += length;
        if (extended) continue;
        switch (code) {
        case 0x01: packet.addMetric(TgBattery, byte(*value)); break;
        case 0x02: packet.addMetric(TgSignal, byte(*value)); break;
        case 0x03: packet.addMetric(TgHeartRate, byte(*value)); break;
        case 0x04: packet.addMetric(TgAttention, byte(*value)); break;
        case 0x05: packet.addMetric(TgMeditation, byte(*value)); break;
        case Raw8:
            if (rawCode == code) packet.rawSamples.append(byte(*value));
            break;
        case Raw16:
            if (length != 2) return row;
            if (rawCode == code) packet.rawSamples.append(qFromBigEndian<qint16>(value));
            break;
        case 0x81: // Legacy ThinkGear band powers: eight big-endian floats.
            if (length != 32) return row;
            for (int band = 0; band < 8; ++band) {
                const auto bits = qFromBigEndian<quint32>(value + band * 4);
                float number;
                std::memcpy(&number, &bits, sizeof(number));
                packet.addMetric(TgDelta + band, std::isfinite(number) ? double(number) : qQNaN());
            }
            break;
        case 0x83: // TGAM band powers: eight unsigned 24-bit values.
            if (length != 24) return row;
            for (int band = 0; band < 8; ++band) {
                const auto *v = value + band * 3;
                packet.addMetric(TgDelta + band, (quint32(byte(v[0])) << 16)
                    | (quint32(byte(v[1])) << 8) | byte(v[2]));
            }
            break;
        case 0x86:
            if (length != 2) return row;
            packet.addMetric(TgRrInterval, qFromBigEndian<quint16>(value));
            break;
        default: break;
        }
    }
    return -1;
}
} // namespace

const std::array<ThinkGearChannelInfo, TgChannelCount> &thinkGearChannels() {
    static const std::array<ThinkGearChannelInfo, TgChannelCount> fields{{
        {"raw", "原始脑波", ""},
        {"signal", "信号质量（噪声值）", ""},
        {"attention", "专注度", ""},
        {"meditation", "放松度", ""},
        {"delta", "Delta 功率", ""},
        {"theta", "Theta 功率", ""},
        {"low-alpha", "低 Alpha 功率", ""},
        {"high-alpha", "高 Alpha 功率", ""},
        {"low-beta", "低 Beta 功率", ""},
        {"high-beta", "高 Beta 功率", ""},
        {"low-gamma", "低 Gamma 功率", ""},
        {"mid-gamma", "中 Gamma 功率", ""},
        {"battery", "电池读数", ""},
        {"heart-rate", "心率", "bpm"},
        {"rr-interval", "RR 间期", "ms"}
    }};
    return fields;
}

int thinkGearChannelIndex(const QString &id) {
    const auto &fields = thinkGearChannels();
    for (int i = 0; i < TgChannelCount; ++i)
        if (id == QLatin1String(fields[i].id)) return i;
    return -1;
}

QByteArray thinkGearSample(const QString &clock) {
    QByteArray data = QByteArray::fromHex("01100342020004460537");
    data.append(QByteArray::fromHex("8318"));
    for (int band = 0; band < 8; ++band) {
        data.append(char(0));
        data.append(char(band + 1));
        data.append(char(16));
    }
    data.append(QByteArray::fromHex("86020320"));
    if (clock == "raw16") data.append(QByteArray::fromHex("8002FFFE"));
    if (clock == "raw8") data.append(QByteArray::fromHex("067E"));
    QByteArray frame(2, char(Sync));
    frame.append(char(data.size()));
    frame.append(data);
    frame.append(char(payloadChecksum(data.constData(), data.size())));
    return frame;
}

void CustomProtocolParser::configureThinkGear(const ProtocolProfile &profile) {
    m_thinkGear = true;
    m_thinkGearLatest.fill(qQNaN());
    const auto clock = profile.definition.value("thinkGear").toObject().value("clock").toString();
    m_thinkGearRawCode = clock == "raw16" ? Raw16 : clock == "raw8" ? Raw8 : 0;
    for (const auto &value : profile.outputChannels()) {
        const auto channel = value.toObject();
        m_thinkGearChannels.append(thinkGearChannelIndex(channel.value("id").toString()));
        Field field;
        field.scale = channel.value("scale").toDouble(1);
        field.bias = channel.value("bias").toDouble();
        m_fields.append(field);
    }
}

void CustomProtocolParser::publishThinkGear() {
    QVector<double> raw, converted;
    raw.reserve(m_thinkGearChannels.size());
    converted.reserve(m_thinkGearChannels.size());
    for (int i = 0; i < m_thinkGearChannels.size(); ++i) {
        const double number = m_thinkGearLatest[m_thinkGearChannels[i]];
        double value;
        raw.append(number);
        converted.append(convert(number, m_fields[i], value) ? value : qQNaN());
    }
    publish(raw, converted);
}

int CustomProtocolParser::processThinkGear(const QByteArray &bytes) {
    static const QByteArray sync(2, char(Sync));
    int pos = 0;
    while (pos < bytes.size()) {
        const int head = bytes.indexOf(sync, pos);
        if (head < 0) {
            // Keep a possible first sync byte for the next read.
            const int end = bytes.size() - (byte(bytes.back()) == Sync ? 1 : 0);
            m_stats.discardedBytes += quint64(end - pos);
            return end;
        }
        int lengthOffset = head + 2;
        while (lengthOffset < bytes.size() && byte(bytes[lengthOffset]) == Sync) ++lengthOffset;
        const int start = lengthOffset - 2;
        m_stats.discardedBytes += quint64(start - pos);
        pos = start;
        if (lengthOffset == bytes.size()) break;
        const int length = byte(bytes[lengthOffset]);
        if (length > MaxPayload) {
            reject(pos, Failure{QStringLiteral("TGAM 负载长度超过 169 字节。"), 2});
            ++m_stats.discardedBytes;
            ++pos;
            continue;
        }
        const int size = length + 4;
        if (bytes.size() - pos < size) break;
        const char *payload = bytes.constData() + pos + 3;
        if (payloadChecksum(payload, length) != byte(payload[length])) {
            reject(pos, Failure{QStringLiteral("TGAM 负载校验失败。"), size - 1}, true);
            ++m_stats.discardedBytes;
            ++pos;
            continue;
        }
        PacketValues packet;
        const int invalid = decodeRows(payload, length, m_thinkGearRawCode, packet);
        if (invalid >= 0) {
            reject(pos, Failure{QStringLiteral("TGAM 字段长度无效或不完整。"), invalid + 3});
            m_stats.discardedBytes += size;
            pos += size;
            continue;
        }
        m_thinkGearPacketSeen = true;
        bool enabledMetric = false;
        for (const int field : m_thinkGearChannels) {
            if (!packet.seen[field]) continue;
            m_thinkGearLatest[field] = packet.metrics[field];
            enabledMetric = true;
        }
        if (!m_thinkGearRawCode && enabledMetric) publishThinkGear();
        for (double sample : packet.rawSamples) {
            m_thinkGearLatest[TgRaw] = sample;
            publishThinkGear();
        }
        pos += size;
    }
    return pos;
}
} // namespace DataProtocols
