#pragma once

#include <QByteArray>
#include <QString>
#include <array>

namespace DataProtocols {
enum ThinkGearChannel {
    TgRaw, TgSignal, TgAttention, TgMeditation,
    TgDelta, TgTheta, TgLowAlpha, TgHighAlpha, TgLowBeta, TgHighBeta, TgLowGamma, TgMidGamma,
    TgBattery, TgHeartRate, TgRrInterval, TgChannelCount
};

struct ThinkGearChannelInfo {
    const char *id;
    const char *name;
    const char *unit;
};

const std::array<ThinkGearChannelInfo, TgChannelCount> &thinkGearChannels();
int thinkGearChannelIndex(const QString &id);
QByteArray thinkGearSample(const QString &clock);
} // namespace DataProtocols
