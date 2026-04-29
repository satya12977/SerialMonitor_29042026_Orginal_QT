#include "rxdataparser.h"
#include "commandmanager.h"
#include <QDateTime>

// ─────────────────────────────────────────────────────────────────────────────
// Constructor
// ─────────────────────────────────────────────────────────────────────────────
RxDataParser::RxDataParser(QObject *parent)
    : QObject(parent)
    , m_isFirstFrame(true)       // No frame has been parsed yet
    , m_previousFrameCounter(0)  // Initial value (unused until first frame)
{

}

// ─────────────────────────────────────────────────────────────────────────────
// computeFrameCounterDifference
//
// Handles three cases:
//   1. Normal increment    : current > previous  => diff = current - previous
//   2. Rollover (wrap)     : current < previous  => diff = (65536 - previous) + current
//   3. Same value          : current == previous => diff = 0  (duplicate frame)
//
// Max frame counter value : 2^16 - 1 = 65535 (quint16)
// After 65535 it rolls back to 0
// ─────────────────────────────────────────────────────────────────────────────
quint32 RxDataParser::computeFrameCounterDifference(quint16 current,quint16 previous) const
{
    if (current >= previous)
    {
        // Normal case or same value (no rollover)
        return static_cast<quint32>(current - previous);
    }
    else
    {
        // Rollover case:
        // Total range of quint16 = 65536 (0x10000)
        // Example: previous = 65530, current = 5
        // diff = (65536 - 65530) + 5 = 6 + 5 = 11
        return static_cast<quint32>((static_cast<quint32>(0x10000) - static_cast<quint32>(previous))
            + static_cast<quint32>(current)
        );
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// parseFrame
// ─────────────────────────────────────────────────────────────────────────────
RxDataFields RxDataParser::parseFrame(const QByteArray &frame26)
{
    RxDataFields fields;
    fields.fullFrame26 = frame26;
    fields.timestamp   = QDateTime::currentDateTime()
                             .toString("yyyy-MM-dd HH:mm:ss.zzz");

    // ── Validate frame size ───────────────────────────────────────────────────
    if (frame26.size() < 26)
    {
        fields.isValid               = false;
        fields.frameCounterDifference = 0;
        return fields;
    }

    fields.isValid = true;

    // ── Extract 8-byte command (Byte 16-23) ───────────────────────────────────
    fields.extracted8 = frame26.mid(16, 8);

    // ── Byte 2 - Bits 0-3 ────────────────────────────────────────────────────
    quint8 byte2 = getByteAt(frame26, 2);
    fields.rs422DriverMainBMU      = (byte2 >> 3) & 0x01;  // Bit 3
    fields.rs422DriverRedundantBMU = (byte2 >> 2) & 0x01;  // Bit 2
    fields.relayStatusDriverA      = (byte2 >> 1) & 0x01;  // Bit 1
    fields.relayStatusDriverB      =  byte2       & 0x01;  // Bit 0

    // ── Byte 3 & 4 - Frame Counter (Big-endian: MSB first) ───────────────────
    quint8  byte3 = getByteAt(frame26, 3);
    quint8  byte4 = getByteAt(frame26, 4);
    fields.frameCounter = (static_cast<quint16>(byte3) << 8) | byte4;

    // ── Frame Counter Difference Logic ────────────────────────────────────────
    //
    //  Rule 1: First frame ever received
    //          → frameCounterDifference = 1  (by definition / requirement)
    //
    //  Rule 2: Subsequent frames
    //          → frameCounterDifference = computeFrameCounterDifference(
    //                                         current, previous)
    //          → Handles normal increment AND rollover at 65535 → 0
    //
    // ─────────────────────────────────────────────────────────────────────────
    if (m_isFirstFrame)
    {
        // First valid frame: difference is defined as 1
        fields.frameCounterDifference = 1;

        // Record this frame counter as previous for next comparison
        m_previousFrameCounter = fields.frameCounter;

        // Mark that we have now processed the first frame
        m_isFirstFrame = false;
    }
    else
    {
        // Compute difference from previous frame counter
        // This naturally handles:
        //   - Normal increment    (e.g. 100 → 105, diff = 5)
        //   - Rollover            (e.g. 65533 → 2,  diff = 5)
        //   - Reset from any point(e.g. 50000 → 0,  diff = 15536)
        fields.frameCounterDifference =
            computeFrameCounterDifference(fields.frameCounter,
                                          m_previousFrameCounter);

        // Update previous frame counter for next call
        m_previousFrameCounter = fields.frameCounter;
    }

    // ── Byte 11 - Bits 0-4 ───────────────────────────────────────────────────
    quint8 byte11 = getByteAt(frame26, 11);
    fields.dataLock             =  byte11        & 0x01;  // Bit 0
    fields.carrierLock          = (byte11 >> 1)  & 0x01;  // Bit 1
    fields.adcIpBelowMax        = (byte11 >> 2)  & 0x01;  // Bit 2
    fields.adcIpAboveMin        = (byte11 >> 3)  & 0x01;  // Bit 3
    fields.tcRxbbMainRedundant  = (byte11 >> 4)  & 0x01;  // Bit 4

    // ── Byte 13 & 14 - Command counts (0-255) ────────────────────────────────
    fields.normalCommandCount      = getByteAt(frame26, 13);
    fields.contingencyCommandCount = getByteAt(frame26, 14);

    // ── Byte 24 - Bits 0, 6, 7 ───────────────────────────────────────────────
    quint8 byte24 = getByteAt(frame26, 24);
    fields.newCommand         =  byte24        & 0x01;  // Bit 0
    fields.normalCommand      = (byte24 >> 6)  & 0x01;  // Bit 6
    fields.contingencyCommand = (byte24 >> 7)  & 0x01;  // Bit 7

    return fields;
}

// ─────────────────────────────────────────────────────────────────────────────
// formatForDisplay
// ─────────────────────────────────────────────────────────────────────────────
QString RxDataParser::formatForDisplay(const RxDataFields &fields)
{
    if (!fields.isValid)
    {
        return QString("INVALID FRAME (size: %1)").arg(fields.fullFrame26.size());
    }

    return QString(
        "[%1] FC:%2 FC_DIFF:%3 | "
        "RS422_DRIVER_MAINBMU:%4 RS422_DRIVER_REDUNDANTBMU:%5 | "
        "DATA_LOCKED:%6 CARRIER_LOCKED:%7 | "
        "NORMAL_COMMAND_CNT:%8 CONTINGENCY_COMMAND_CNT:%9 | "
        "NORMAL_COMMAND:%10 CONTINGENCY_COMMAND:%11 NEW_COMMAND:%12")
        .arg(fields.timestamp)
        .arg(fields.frameCounter)
        .arg(fields.frameCounterDifference)   // New field in display
        .arg(fields.rs422DriverMainBMU)        // 1=ON,    0=OFF
        .arg(fields.rs422DriverRedundantBMU)   // 1=ON,    0=OFF
        .arg(fields.dataLock)                  // 1=Right, 0=Wrong
        .arg(fields.carrierLock)               // 1=Right, 0=Wrong
        .arg(fields.normalCommandCount)
        .arg(fields.contingencyCommandCount)
        .arg(fields.normalCommand)             // 1=Yes, 0=No
        .arg(fields.contingencyCommand)        // 1=Yes, 0=No
        .arg(fields.newCommand);               // 1=New, 0=Not new
}

// ─────────────────────────────────────────────────────────────────────────────
// toHexString
// ─────────────────────────────────────────────────────────────────────────────
QString RxDataParser::toHexString(const QByteArray &data)
{
    QString result;
    for (int i = 0; i < data.size(); ++i)
    {
        result += QString("%1 ")
                      .arg(static_cast<quint8>(
                               static_cast<unsigned char>(data.at(i))),
                           2, 16, QChar('0'))
                      .toUpper();
    }
    return result.trimmed();
}
