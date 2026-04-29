#include "datacompare.h"
#include "commandmanager.h"
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QElapsedTimer>
#include <QDebug>
#include <QThread>
#include <QApplication>
#include <QVector>
#include <QDateTime>
#include <QTimer>

DataCompare::DataCompare(QObject *parent)
    : QObject(parent), m_minRep(1), m_maxRep(8), m_expectedCmdCount(320), m_running(false)
{
}

bool DataCompare::loadExpectedCommands(const QString &filePath, QString &error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        error = "Cannot open expected commands file: " + filePath;
        return false;
    }

    m_expectedCommands.clear();
    QTextStream in(&file);
    int lineNum = 0;

    while (!in.atEnd()) {
        lineNum++;
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith("//"))
            continue;

        QByteArray cmd = parseHexLine(line);
        if (cmd.size() == 8) {
            m_expectedCommands.append(cmd);
        } else if (cmd.size() == 26) {
            QByteArray extracted = cmd.mid(16, 8);
            m_expectedCommands.append(extracted);
        } else if (cmd.size() > 0) {
            qDebug() << "Line" << lineNum << ": Expected 8 or 26 bytes, got" << cmd.size();
        }
    }

    file.close();

    if (m_expectedCommands.isEmpty()) {
        error = "No valid commands found in expected file";
        return false;
    }

    m_expectedCmdCount = m_expectedCommands.size();
    error = QString("Loaded %1 expected commands").arg(m_expectedCommands.size());
    return true;
}

bool DataCompare::loadReceivedData(const QString &filePath, QString &error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        error = "Cannot open received data file: " + filePath;
        return false;
    }

    qint64 fileSize = file.size();
    qDebug() << "Loading received data file:" << fileSize / (1024.0 * 1024.0) << "MB";

    m_receivedFrames.clear();
    m_receivedFrames.reserve(fileSize / 100);

    QTextStream in(&file);
    in.setCodec("UTF-8");

    int lineNum = 0;
    int validFrames = 0;
    int invalidFrames = 0;

    const int PROGRESS_INTERVAL = 10000;

    // Docklight format support
    QRegularExpression docklightRx(R"(\[RX\]\s*-\s*(.+))");
    QRegularExpression timestampRx(R"(^\d{2}-\d{2}-\d{4}\s+\d{2}:\d{2}:\d{2}\.\d{3})");

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        lineNum++;

        if (lineNum % PROGRESS_INTERVAL == 0) {
            qDebug() << "  Loaded" << validFrames << "frames ("
                     << (file.pos() * 100 / fileSize) << "%)";
            QApplication::processEvents();
        }

        if (line.isEmpty() ||
            line.startsWith("Docklight") ||
            line.startsWith('#') ||
            line.startsWith("//"))
            continue;

        // Extract hex data from line
        QString hexData;

        // Check if it's Docklight format
        if (timestampRx.match(line).hasMatch()) {
            QRegularExpressionMatch match = docklightRx.match(line);
            if (match.hasMatch()) {
                hexData = match.captured(1).trimmed();
            } else {
                continue;
            }
        } else {
            hexData = line;
        }

        if (hexData.isEmpty()) continue;

        // Parse all hex bytes from this line (may contain multiple frames)
        QByteArray allBytes = parseHexLine(hexData);

        // Extract 26-byte frames
        int offset = 0;
        while (offset + 26 <= allBytes.size()) {
            bool foundStart = false;
            for (int i = offset; i <= allBytes.size() - 26; ++i) {
                if (static_cast<quint8>(allBytes.at(i)) == START_BYTE_1 &&
                    static_cast<quint8>(allBytes.at(i + 1)) == START_BYTE_2) {
                    offset = i;
                    foundStart = true;
                    break;
                }
            }

            if (!foundStart) break;

            QByteArray frame = allBytes.mid(offset, 26);

            if (frame.size() == 26) {
                if (static_cast<quint8>(frame.at(0)) == START_BYTE_1 &&
                    static_cast<quint8>(frame.at(1)) == START_BYTE_2 &&
                    static_cast<quint8>(frame.at(25)) == END_BYTE) {
                    m_receivedFrames.append(frame);
                    validFrames++;
                } else {
                    invalidFrames++;
                    if (invalidFrames <= 5) {
                        qDebug() << "Line" << lineNum << ": Invalid frame markers at offset" << offset;
                    }
                }
            }

            offset += 26;
        }
    }

    file.close();

    if (m_receivedFrames.isEmpty()) {
        error = "No valid 26-byte frames found in received file";
        return false;
    }

    qDebug() << "Load complete: Valid=" << validFrames
             << "Invalid=" << invalidFrames
             << "Total lines=" << lineNum;

    error = QString("Loaded %1 received frames (%2 MB)")
        .arg(validFrames)
        .arg(fileSize / (1024.0 * 1024.0), 0, 'f', 2);

    return true;
}

QByteArray DataCompare::parseHexLine(const QString &line)
{
    QByteArray result;
    result.reserve(26);

    int nibble = -1;
    quint8 currentByte = 0;

    for (int i = 0; i < line.length(); ++i) {
        QChar c = line.at(i);
        int value = -1;

        if (c >= '0' && c <= '9') {
            value = c.unicode() - '0';
        } else if (c >= 'A' && c <= 'F') {
            value = c.unicode() - 'A' + 10;
        } else if (c >= 'a' && c <= 'f') {
            value = c.unicode() - 'a' + 10;
        }

        if (value >= 0) {
            if (nibble < 0) {
                currentByte = value << 4;
                nibble = 1;
            } else {
                currentByte |= value;
                result.append(static_cast<char>(currentByte));
                nibble = -1;
                currentByte = 0;
            }
        }
    }

    return result;
}

QByteArray DataCompare::extractCommand(const QByteArray &frame26)
{
    if (frame26.size() < 24) return QByteArray();
    return frame26.mid(16, 8);
}

void DataCompare::startCompare()
{
    if (m_expectedCommands.isEmpty() || m_receivedFrames.isEmpty()) {
        emit errorOccurred("Load both expected and received files first");
        return;
    }

    m_running = true;
    m_result = CompareResult();

    QTimer::singleShot(100, this, &DataCompare::processComparison);
}

void DataCompare::stopCompare()
{
    m_running = false;
}

void DataCompare::processComparison()
{
    QElapsedTimer timer;
    timer.start();

    int totalFrames = m_receivedFrames.size();
    int expectedPerLoop = m_expectedCmdCount;

    qDebug() << "===============================================================";
    qDebug() << "OFFLINE COMPARE STARTED";
    qDebug() << "  Mode: Order-independent, skip duplicates";
    qDebug() << "  Expected commands/loop:" << expectedPerLoop;
    qDebug() << "  Total received frames :" << totalFrames;
    qDebug() << "===============================================================";

    emit progressUpdate(0, totalFrames, "Starting comparison...");

    // Pre-extract all commands
    qDebug() << "Pre-extracting commands from frames...";
    QVector<QByteArray> extractedCommands;
    extractedCommands.reserve(totalFrames);

    for (int i = 0; i < totalFrames; ++i) {
        if (i % 50000 == 0) {
            emit progressUpdate(i, totalFrames,
                QString("Extracting: %1/%2").arg(i).arg(totalFrames));
            QApplication::processEvents();
        }
        extractedCommands.append(extractCommand(m_receivedFrames.at(i)));
    }

    qDebug() << "Extraction complete. Starting loop comparison...";

    int frameIndex = 0;
    int currentLoop = 0;

    while (frameIndex < totalFrames && m_running) {
        QSet<QByteArray> uniqueReceivedSet;
        int loopStartFrame = frameIndex;
        int framesProcessed = 0;

        // Collect unique commands for this loop
        while (frameIndex < totalFrames &&
               uniqueReceivedSet.size() < expectedPerLoop &&
               framesProcessed < (expectedPerLoop * 100)) {

            const QByteArray &cmd = extractedCommands.at(frameIndex);

            // Add to set (duplicates automatically ignored)
            uniqueReceivedSet.insert(cmd);

            frameIndex++;
            framesProcessed++;

            // Progress
            if (frameIndex % 10000 == 0) {
                int estimatedLoops = totalFrames / (expectedPerLoop * 8);
                emit progressUpdate(frameIndex, totalFrames,
                    QString("Loop %1/%2: Found %3/%4 unique (processed %5 frames)")
                        .arg(currentLoop + 1)
                        .arg(estimatedLoops)
                        .arg(uniqueReceivedSet.size())
                        .arg(expectedPerLoop)
                        .arg(framesProcessed));
                QApplication::processEvents();
            }
        }

        // Convert set to list
        QList<QByteArray> uniqueReceivedList = uniqueReceivedSet.values();

        qDebug() << "Loop" << (currentLoop + 1)
                 << ": Collected" << uniqueReceivedSet.size() << "unique from"
                 << framesProcessed << "frames";

        // Compare this loop
        if (!uniqueReceivedList.isEmpty()) {
            compareLoop(currentLoop, uniqueReceivedList);
            currentLoop++;

            if (currentLoop % 10 == 0) {
                QApplication::processEvents();
            }
        }

        if (framesProcessed >= (expectedPerLoop * 100) && uniqueReceivedSet.size() < expectedPerLoop) {
            qDebug() << "  Warning: Only found" << uniqueReceivedSet.size()
                     << "unique after" << framesProcessed << "frames";
        }

        if (!m_running) break;
    }

    m_result.totalLoops = currentLoop;
    m_result.processingTimeMs = timer.elapsed();

    // Calculate statistics
    int totalMatched = 0;
    int totalExpected = 0;
    for (int loop = 0; loop < m_result.totalLoops; ++loop) {
        totalMatched += m_result.matchedCountPerLoop.value(loop, 0);
        totalExpected += m_result.totalCommandsPerLoop.value(loop, 0);
    }

    m_result.matchPercentage = totalExpected > 0
        ? (totalMatched * 100.0 / totalExpected)
        : 0.0;

    double timeSec = m_result.processingTimeMs / 1000.0;
    double framesPerSec = totalFrames / timeSec;

    QString line1 = QString("=").repeated(60);
    QString line2 = QString("-").repeated(60);

    m_result.summary = QString(
        "%1\n"
        "COMPARISON COMPLETE\n"
        "%2\n"
        "Mode            : Order-independent, skip duplicates\n"
        "Complete Loops  : %3 (100%% match)\n"
        "Partial Loops   : %4 (some missed)\n"
        "Total Loops     : %5\n"
        "%6\n"
        "Overall Match   : %7/%8 (%9%%)\n"
        "Processing Time : %10 s (%11 fps)\n"
        "Total Frames    : %12\n"
        "%13")
        .arg(line1)
        .arg(line1)
        .arg(m_result.completeLoops)
        .arg(m_result.partialLoops)
        .arg(m_result.totalLoops)
        .arg(line2)
        .arg(totalMatched)
        .arg(totalExpected)
        .arg(m_result.matchPercentage, 0, 'f', 2)
        .arg(timeSec, 0, 'f', 2)
        .arg(framesPerSec, 0, 'f', 0)
        .arg(totalFrames)
        .arg(line1);

    qDebug() << "\n" << m_result.summary;

    m_running = false;
    emit progressUpdate(totalFrames, totalFrames, "Complete");
    emit compareComplete(m_result);
}

void DataCompare::compareLoop(int loopNum, const QList<QByteArray> &receivedCmds)
{
    int expectedCount = m_expectedCommands.size();
    int receivedCount = receivedCmds.size();

    // Create set for order-independent comparison
    QSet<QByteArray> receivedSet = QSet<QByteArray>(receivedCmds.begin(), receivedCmds.end());

    QList<int> missedIndices;
    int matchedCount = 0;

    // Check each expected command (order doesn't matter)
    for (int i = 0; i < expectedCount; ++i) {
        if (receivedSet.contains(m_expectedCommands.at(i))) {
            matchedCount++;
        } else {
            missedIndices.append(i);
        }
    }

    m_result.matchedCountPerLoop[loopNum] = matchedCount;
    m_result.totalCommandsPerLoop[loopNum] = expectedCount;
    m_result.receivedCountPerLoop[loopNum] = receivedCount;
    m_result.missedCommandsPerLoop[loopNum] = missedIndices;

    if (matchedCount == expectedCount && missedIndices.isEmpty()) {
        m_result.completeLoops++;
    } else {
        m_result.partialLoops++;
    }

    // Debug output - ONLY IF MATCHED >= 2
    if (matchedCount >= 2) {
        QString status = (matchedCount == expectedCount && missedIndices.isEmpty()) ? "PASS" : "FAIL";
        qDebug() << "Loop" << (loopNum + 1) << ":" << status
                 << "| Matched:" << matchedCount << "/" << expectedCount
                 << "| Received:" << receivedCount
                 << "| Missed:" << missedIndices.size()
                 << "| (Order-independent)";

        // Show ALL missed commands
        if (!missedIndices.isEmpty()) {
            qDebug() << "  Missed commands (" << missedIndices.size() << "):";
            for (int idx : missedIndices) {
                if (idx >= 0 && idx < m_expectedCommands.size()) {
                    QByteArray cmd = m_expectedCommands.at(idx);
                    QString hexStr;
                    for (int i = 0; i < cmd.size(); ++i) {
                        if (i > 0) hexStr += " ";
                        hexStr += QString("%1").arg(static_cast<quint8>(cmd.at(i)), 2, 16, QChar('0')).toUpper();
                    }
                    qDebug() << "    Cmd" << (idx + 1) << ":" << hexStr;
                }
            }
        }
    } else {
        qDebug() << "Loop" << (loopNum + 1) << ": SKIP (matched=" << matchedCount << ", < 2)";
    }

    emit loopFound(loopNum, matchedCount, expectedCount, receivedCount);
}

bool DataCompare::saveCompareLog(const QString &filePath, QString &error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        error = "Cannot write to file: " + filePath;
        return false;
    }

    QTextStream out(&file);
    out.setCodec("UTF-8");

    QString line1 = QString("=").repeated(63);
    QString line2 = QString("-").repeated(63);

    // Header
    out << line1 << "\n";
    out << "OFFLINE DATA COMPARE LOG\n";
    out << line1 << "\n";
    out << "Generated: " << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n";
    out << "Expected Commands: " << m_expectedCommands.size() << "\n";
    out << "Received Frames: " << m_receivedFrames.size() << "\n";
    out << "Comparison Mode: Order-independent + Skip duplicates\n";
    out << "Filter: Only loops with matched >= 2 are logged\n";
    out << line2 << "\n\n";

    // All Expected Commands
    out << "ALL EXPECTED COMMANDS:\n";
    out << line2 << "\n";
    for (int i = 0; i < m_expectedCommands.size(); ++i) {
        QByteArray cmd = m_expectedCommands.at(i);
        QString hexCmd;
        for (int j = 0; j < cmd.size(); ++j) {
            if (j > 0) hexCmd += " ";
            hexCmd += QString("%1").arg(static_cast<quint8>(cmd.at(j)), 2, 16, QChar('0')).toUpper();
        }
        out << "  Cmd" << QString::number(i + 1).rightJustified(4) << ": " << hexCmd << "\n";
    }
    out << "\n";

    // Summary
    out << m_result.summary << "\n\n";

    // Detailed loop results
    out << line1 << "\n";
    out << "DETAILED LOOP RESULTS (Matched >= 2 only)\n";
    out << line1 << "\n\n";

    int logsWritten = 0;
    for (int loop = 0; loop < m_result.totalLoops; ++loop) {
        int matched = m_result.matchedCountPerLoop.value(loop, 0);

        if (matched < 2) {
            continue;
        }

        int total = m_result.totalCommandsPerLoop.value(loop, 0);
        int received = m_result.receivedCountPerLoop.value(loop, 0);
        QList<int> missed = m_result.missedCommandsPerLoop.value(loop);

        QString status = (matched == total) ? "PASS" : "FAIL";

        out << "Loop " << (loop + 1) << ": " << status << "\n";
        out << "  Matched  : " << matched << "/" << total << "\n";
        out << "  Received : " << received << " frames\n";

        if (!missed.isEmpty()) {
            out << "  Missed Commands (" << missed.size() << "):\n";

            // Show ALL missed commands
            for (int idx : missed) {
                if (idx >= 0 && idx < m_expectedCommands.size()) {
                    QByteArray cmd = m_expectedCommands.at(idx);
                    QString hexCmd;
                    for (int i = 0; i < cmd.size(); ++i) {
                        if (i > 0) hexCmd += " ";
                        hexCmd += QString("%1").arg(static_cast<quint8>(cmd.at(i)), 2, 16, QChar('0')).toUpper();
                    }

                    out << "    Cmd" << QString::number(idx + 1).rightJustified(4) << ": " << hexCmd << "\n";
                }
            }
        }
        out << "\n";
        logsWritten++;
    }

    // Statistics
    out << line1 << "\n";
    out << "STATISTICS\n";
    out << line1 << "\n";
    out << "Complete Loops    : " << m_result.completeLoops << "\n";
    out << "Partial Loops     : " << m_result.partialLoops << "\n";
    out << "Total Loops       : " << m_result.totalLoops << "\n";
    out << "Logged Loops      : " << logsWritten << " (matched >= 2)\n";
    out << "Match Percentage  : " << QString::number(m_result.matchPercentage, 'f', 2) << "%\n";
    out << "Processing Time   : " << m_result.processingTimeMs << " ms\n";
    out << line1 << "\n";

    file.close();
    error = "Log saved successfully";
    return true;
}
