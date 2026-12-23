#include "CustomProtocolParser.h"
#include "ProtocolParserFactory.h"
#include "ProtocolSampleGenerator.h"

#include <QCoreApplication>
#include <cmath>
#include <iostream>
#include <memory>

using namespace DataProtocols;
#define VERIFY(condition) do { if (!(condition)) { std::cerr << "ThinkGear failure at line " << __LINE__ << ": " #condition << '\n'; return 1; } } while (0)

static QByteArray packet(const QByteArray &payload) {
    int sum = 0;
    for (unsigned char byte : payload) sum += byte;
    return QByteArray::fromHex("AAAA") + char(payload.size()) + payload + char(255 - (sum & 255));
}
static QByteArray hexPacket(const char *hex) { return packet(QByteArray::fromHex(hex)); }

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    auto definition = ProtocolProfileValidator::thinkGearTemplate();
    ProtocolProfile profile;
    QString error;
    VERIFY(ProtocolProfileValidator::profile(definition, profile, error));
    VERIFY(profile.isThinkGear() && profile.outputChannelNames().size() == TgChannelCount);
    VERIFY(profile.serialBaudRate() == 0);
    const auto settings = definition.value("thinkGear").toObject();
    auto legacy = definition;
    auto legacySettings = settings;
    legacySettings.insert("baudRate", 57600);
    legacy.insert("thinkGear", legacySettings);
    VERIFY(ProtocolProfileValidator::profile(legacy, profile, error) && profile.serialBaudRate() == 57600);
    VERIFY(!profile.definition.value("thinkGear").toObject().contains("baudRate"));
    legacySettings.insert("applySettings", false);
    legacy.insert("thinkGear", legacySettings);
    VERIFY(ProtocolProfileValidator::profile(legacy, profile, error) && profile.serialBaudRate() == 0);
    auto channels = definition.value("channels").toArray();
    auto raw = channels[0].toObject();
    raw.insert("name", "My EEG");
    raw.insert("scale", 0.5);
    channels[0] = raw;
    definition.insert("channels", channels);
    definition.insert("recordingValueMode", "converted");
    VERIFY(ProtocolProfileValidator::profile(definition, profile, error));
    VERIFY(profile.outputChannelNames().first() == "My EEG");
    ProtocolSelection selection;
    selection.kind = "custom";
    selection.id = profile.id;
    ProtocolSnapshot saved, loaded;
    saved.profiles = {profile};
    saved.shared = selection;
    const auto document = ProtocolProfileValidator::encode(saved, true, error);
    VERIFY(ProtocolProfileValidator::decode(document, true, loaded, error));
    VERIFY(loaded.profiles.first().definition == profile.definition && loaded.shared.id == profile.id);

    const auto badChecksum = QByteArray::fromHex("AAAA02026400");
    const auto badRow = hexPacket("80020007831800");
    const auto legacyBands = hexPacket("81203FC0000040000000404000004080000040A0000040C0000040E0000041000000");
    // The vendor's displayed checksum D5 does not match its listed payload.
    const auto vendorPayload = QByteArray::fromHex("02C8831818D48B13D1690258C1173BDC02500003CB9D036D3B037E8904000500");
    const auto vendorBands = packet(vendorPayload);
    auto vendorWithBadChecksum = vendorBands;
    vendorWithBadChecksum[vendorWithBadChecksum.size() - 1] = char(0xd5);
    const auto stream = QByteArray::fromHex("10AAAAFF") + hexPacket("80028000")
        + hexPacket("055502015504638903AAAA040246") + badChecksum + badRow + legacyBands
        + QByteArray(2, char(0xaa)) + hexPacket("8002AAAA8002FFFE")
        + vendorWithBadChecksum + vendorBands + hexPacket("80020010");
    for (const int chunk : {1, 3, 19, stream.size()}) {
        std::unique_ptr<ProtocolParser> parser(ProtocolParserFactory::create(selection, profile, nullptr, error));
        auto *custom = qobject_cast<CustomProtocolParser *>(parser.get());
        VERIFY(custom && custom->channelNames().first() == "My EEG");
        QVector<QVector<double>> samples, recorded;
        QObject::connect(custom, &ProtocolParser::channelsUpdated, [&](const auto &v) { samples.append(v); });
        QObject::connect(custom, &ProtocolParser::recordingFrameReady, [&](const auto &v) { recorded.append(v); });
        QByteArray pending;
        for (int i = 0; i < stream.size(); i += chunk) {
            pending += stream.mid(i, chunk);
            pending.remove(0, custom->processData(pending.constData(), pending.size()));
        }
        VERIFY(pending.isEmpty() && samples.size() == 4 && recorded.size() == 4);
        VERIFY(samples[0].size() == TgChannelCount && samples[0][TgRaw] == -16384
            && std::isnan(samples[0][TgSignal]) && std::isnan(samples[0][TgHeartRate]));
        VERIFY(samples[1][TgRaw] == -10923 && samples[1][TgDelta] == 1.5 && samples[1][TgMidGamma] == 8);
        VERIFY(samples[2][TgRaw] == -1 && std::isnan(samples[2][TgAttention]));
        VERIFY(samples[3][TgSignal] == 200 && samples[3][TgDelta] == 0x18d48b);
        VERIFY(recorded[3][TgRaw] == samples[3][TgRaw] && recorded[3][TgDelta] == samples[3][TgDelta]
            && std::isnan(recorded[3][TgRrInterval]) && custom->stats().checksumFailures == 2 && custom->stats().rejectedFrames >= 4);
        custom->reset();
        const auto frame = hexPacket("80020001");
        VERIFY(custom->processData(frame.constData(), frame.size()) == frame.size() && std::isnan(samples.last()[TgSignal]));
    }

    for (const QString &clock : {QString("raw8"), QString("metrics")}) {
        auto options = settings;
        options.insert("clock", clock);
        definition.insert("thinkGear", options);
        VERIFY(ProtocolProfileValidator::profile(definition, profile, error));
        QByteArray sample;
        VERIFY(ProtocolSampleGenerator::generate(profile, sample, error) && sample.startsWith(QByteArray::fromHex("AAAA")));
        std::unique_ptr<ProtocolParser> parser(ProtocolParserFactory::create(selection, profile, nullptr, error));
        QVector<QVector<double>> samples;
        QObject::connect(parser.get(), &ProtocolParser::channelsUpdated, [&](const auto &v) { samples.append(v); });
        const auto input = hexPacket("80020005") + hexPacket("0232") + hexPacket("067F");
        VERIFY(parser->processData(input.constData(), input.size()) == input.size() && samples.size() == 1);
        if (clock == "metrics") VERIFY(samples.first().size() == TgChannelCount - 1 && samples.first()[0] == 50);
        else VERIFY(samples.first()[TgRaw] == 63.5 && samples.first()[TgSignal] == 50);
    }
    const auto malformed = definition.value("channels").toArray().first();
    channels.append(malformed);
    definition.insert("channels", channels);
    VERIFY(!ProtocolProfileValidator::profile(definition, profile, error));
    std::cout << "ThinkGear mixed packets, checksums, splitting, two RAW widths, metrics, conversion and profile round-trip passed.\n";
}
