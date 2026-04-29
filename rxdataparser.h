#ifndef RXDATAPARSER_H
#define RXDATAPARSER_H

#include <QObject>
#include <QByteArray>
#include <QString>

struct RxDataFields {
    bool isValid = false;

    // Raw data
    QByteArray fullFrame26;
    QByteArray extracted8;

    // Byte 2 - Bits 0-3
    quint8 rs422DriverMainBMU;       // Bit 3
    quint8 rs422DriverRedundantBMU;  // Bit 2
    quint8 relayStatusDriverA;       // Bit 1
    quint8 relayStatusDriverB;       // Bit 0

    // Byte 3 & 4 - Frame Counter (MSB-LSB)
    quint16 frameCounter;

    // Byte 11 - Bits 0-4
    quint8 dataLock;                 // Bit 0
    quint8 carrierLock;              // Bit 1
    quint8 adcIpBelowMax;            // Bit 2
    quint8 adcIpAboveMin;            // Bit 3
    quint8 tcRxbbMainRedundant;      // Bit 4 (0=Main, 1=Redundant)

    // Byte 13 & 14 - Command counts (0-255)
    quint8 normalCommandCount;       // Byte 13
    quint8 contingencyCommandCount;  // Byte 14

    // Byte 24 - Bits
    quint8 newCommand;               // Bit 0
    quint8 normalCommand;            // Bit 6
    quint8 contingencyCommand;       // Bit 7

    QString timestamp;

    // Frame counter difference
    // First frame  => difference = 1
    // Next frames  => current frameCounter - previous frameCounter
    // Handles rollover at 2^16 (65536)
    quint32 frameCounterDifference;
};

class RxDataParser : public QObject
{
    Q_OBJECT

public:
    explicit RxDataParser(QObject *parent = nullptr);

    // Instance method - maintains state for frame counter tracking
    RxDataFields parseFrame(const QByteArray &frame26);

    static QString formatForDisplay(const RxDataFields &fields);
    static QString toHexString(const QByteArray &data);

private:
    // Frame counter state tracking
    bool    m_isFirstFrame;        // True until first valid frame is parsed
    quint16 m_previousFrameCounter; // Stores last valid frame counter

    // Helper function to safely extract byte as unsigned
    static inline quint8 getByteAt(const QByteArray &data, int index)
    {
        return static_cast<quint8>(static_cast<unsigned char>(data.at(index)));
    }

    // Computes frame counter difference handling 2^16 rollover
    // Returns: difference accounting for wrap-around
    quint32 computeFrameCounterDifference(quint16 current, quint16 previous) const;
};

#endif // RXDATAPARSER_H
