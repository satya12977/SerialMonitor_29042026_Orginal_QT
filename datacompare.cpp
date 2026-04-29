#include "datacompare.h"
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QElapsedTimer>
#include <QDebug>
#include <QDateTime>
#include <QTimer>

// ─────────────────────────────────────────────────────────────────────────────
// Constructor
// ─────────────────────────────────────────────────────────────────────────────
DataCompare::DataCompare(QObject *parent)
    : QObject(parent)
    , m_minRep(1)
    , m_maxRep(16)
    , m_expectedCmdCount(0)
    , m_running(false)
{}

// ─────────────────────────────────────────────────────────────────────────────
// Helpers
// ─────────────────────────────────────────────────────────────────────────────
bool DataCompare::isValidFrame(const QByteArray &frame) const
{
    return (frame.size() == FRAME_SIZE &&
            static_cast<quint8>(frame.at(0))  == START_BYTE_1 &&
            static_cast<quint8>(frame.at(1))  == START_BYTE_2 &&
            static_cast<quint8>(frame.at(25)) == END_BYTE);
}

QByteArray DataCompare::extractCommand(const QByteArray &frame26) const
{
    if (frame26.size() < CMD_OFFSET + CMD_SIZE)
        return QByteArray();
    return frame26.mid(CMD_OFFSET, CMD_SIZE);
}

bool DataCompare::isZeroCommand(const QByteArray &cmd) const
{
    for (int i = 0; i < cmd.size(); ++i)
        if (cmd.at(i) != 0x00) return false;
    return true;
}

QByteArray DataCompare::parseHexLine(const QString &line) const
{
    QByteArray result;
    int    nibble      = -1;
    quint8 currentByte = 0;

    for (QChar c : line)
    {
        int value = -1;
        if      (c >= '0' && c <= '9') value = c.unicode() - '0';
        else if (c >= 'A' && c <= 'F') value = c.unicode() - 'A' + 10;
        else if (c >= 'a' && c <= 'f') value = c.unicode() - 'a' + 10;

        if (value >= 0)
        {
            if (nibble < 0)
            {
                currentByte = static_cast<quint8>(value << 4);
                nibble = 1;
            }
            else
            {
                currentByte |= static_cast<quint8>(value);
                result.append(static_cast<char>(currentByte));
                nibble      = -1;
                currentByte = 0;
            }
        }
    }
    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
// loadExpectedCommands
// ─────────────────────────────────────────────────────────────────────────────
bool DataCompare::loadExpectedCommands(const QString &filePath, QString &error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        error = "Cannot open expected commands file: " + filePath;
        return false;
    }

    QVector<QByteArray> temp;
    QTextStream in(&file);
    int lineNum = 0;

    while (!in.atEnd())
    {
        ++lineNum;
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith("//"))
            continue;

        QByteArray raw = parseHexLine(line);

        if (raw.size() == CMD_SIZE)
        {
            temp.append(raw);
        }
        else if (raw.size() == FRAME_SIZE)
        {
            temp.append(raw.mid(CMD_OFFSET, CMD_SIZE));
        }
        else if (!raw.isEmpty())
        {
            qDebug() << "Line" << lineNum
                     << ": expected 8 or 26 bytes, got" << raw.size() << "– skipped";
        }
    }
    file.close();

    if (temp.isEmpty())
    {
        error = "No valid commands found in expected file";
        return false;
    }

    m_expectedCommands  = temp;
    m_expectedCmdCount  = temp.size();
    error = QString("Loaded %1 expected commands").arg(QString::number(temp.size()));
    qDebug() << error;
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// loadReceivedDataHelper
// ─────────────────────────────────────────────────────────────────────────────
bool DataCompare::loadReceivedDataHelper(const QString       &filePath,
                                         QVector<QByteArray> &frames,
                                         const QString       &fileLabel,
                                         QString             &error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        error = QString("%1: Cannot open file %2").arg(fileLabel, filePath);
        return false;
    }

    qint64 fileSize = qMax(file.size(), (qint64)1);
    qDebug() << "Loading" << fileLabel << ":"
             << QString::number(fileSize / 1024.0 / 1024.0, 'f', 2) << "MB";

    frames.clear();

    QTextStream in(&file);
    in.setCodec("UTF-8");

    QRegularExpression rxLine  (R"(\[RX\]\s*-\s*(.+))");
    QRegularExpression rxStamp (R"(^\d{2}-\d{2}-\d{4}\s+\d{2}:\d{2}:\d{2}\.\d{3})");

    QByteArray allBytes;
    int lineNum = 0;

    while (!in.atEnd())
    {
        QString line = in.readLine().trimmed();
        ++lineNum;

        if (line.isEmpty()                  ||
            line.startsWith('#')            ||
            line.startsWith("//")           ||
            line.startsWith("Docklight"))
            continue;

        if (lineNum % 10000 == 0)
        {
            int pct = static_cast<int>((file.pos() * 100) / fileSize);
            qDebug() << " " << fileLabel << "loading:" << QString::number(pct) << "%";
            QApplication::processEvents();
        }

        QString hexData;
        if (rxStamp.match(line).hasMatch())
        {
            QRegularExpressionMatch m = rxLine.match(line);
            if (m.hasMatch())
                hexData = m.captured(1).trimmed();
            else
                continue;
        }
        else
        {
            hexData = line;
        }

        if (!hexData.isEmpty())
            allBytes.append(parseHexLine(hexData));
    }
    file.close();

    qDebug() << fileLabel << "– raw bytes:" << allBytes.size();

    int valid   = 0;
    int invalid = 0;
    int offset  = 0;

    while (offset + FRAME_SIZE <= allBytes.size())
    {
        bool found = false;
        for (int i = offset; i <= allBytes.size() - FRAME_SIZE; ++i)
        {
            if (static_cast<quint8>(allBytes.at(i))     == START_BYTE_1 &&
                static_cast<quint8>(allBytes.at(i + 1)) == START_BYTE_2)
            {
                offset = i;
                found  = true;
                break;
            }
        }
        if (!found) break;
        if (offset + FRAME_SIZE > allBytes.size()) break;

        QByteArray frame = allBytes.mid(offset, FRAME_SIZE);

        if (isValidFrame(frame))
        {
            frames.append(frame);
            ++valid;
        }
        else
        {
            ++invalid;
        }
        offset += FRAME_SIZE;
    }

    if (frames.isEmpty())
    {
        error = QString("No valid 26-byte frames found in %1").arg(fileLabel);
        return false;
    }

    error = QString("%1: loaded %2 valid frames (%3 invalid)")
                .arg(fileLabel)
                .arg(QString::number(valid))
                .arg(QString::number(invalid));
    qDebug() << error;
    return true;
}

bool DataCompare::loadReceivedData (const QString &fp, QString &err)
{ return loadReceivedDataHelper(fp, m_receivedFrames,  "Received File",   err); }

bool DataCompare::loadReceivedData1(const QString &fp, QString &err)
{ return loadReceivedDataHelper(fp, m_receivedFrames1, "Received File 1", err); }

bool DataCompare::loadReceivedData2(const QString &fp, QString &err)
{ return loadReceivedDataHelper(fp, m_receivedFrames2, "Received File 2", err); }

// ─────────────────────────────────────────────────────────────────────────────
// extractLoopsFromFrames
// ─────────────────────────────────────────────────────────────────────────────
// ─────────────────────────────────────────────────────────────────────────────
// extractLoopsFromFrames
//
// Extract commands and split into loops based on START/END markers
// Rules:
//   1. Loop starts when we see expected[0] (START marker)
//   2. Loop ends when we see expected[last] (END marker)
//   3. Discard all-zero commands
//   4. Discard commands NOT in expected list (extras)  ← NEW
//   5. Within one loop, keep only FIRST occurrence of each command
//   6. Commands BEFORE first START or AFTER last END are discarded
// ─────────────────────────────────────────────────────────────────────────────
QVector<QList<QByteArray>>
DataCompare::extractLoopsFromFrames(const QVector<QByteArray> &frames,
                                    const QString             &fileLabel) const
{
    QVector<QList<QByteArray>> loops;

    if (m_expectedCommands.isEmpty())
    {
        qDebug() << fileLabel << "- No expected commands loaded";
        return loops;
    }

    const QByteArray &loopStart = m_expectedCommands.first();
    const QByteArray &loopEnd   = m_expectedCommands.last();

    // ══════════════════════════════════════════════════════════════════════════
    // Build expected command set for O(1) lookup
    // ══════════════════════════════════════════════════════════════════════════
    QSet<QByteArray> expectedSet(m_expectedCommands.begin(), m_expectedCommands.end());

    qDebug() << "\n" << QString("=").repeated(70);
    qDebug() << fileLabel << "- Loop Extraction Started (STRICT MODE)";
    qDebug() << QString("  Loop START marker: %1")
                    .arg(QString::fromLatin1(loopStart.toHex(static_cast<char>(' ')).toUpper()));
    qDebug() << QString("  Loop END marker  : %1")
                    .arg(QString::fromLatin1(loopEnd.toHex(static_cast<char>(' ')).toUpper()));
    qDebug() << QString("  Total frames     : %1").arg(QString::number(frames.size()));
    qDebug() << QString("  Expected commands: %1").arg(QString::number(m_expectedCommands.size()));
    qDebug() << QString("=").repeated(70);

    QList<QByteArray> currentLoop;
    QSet<QByteArray>  seenInLoop;
    bool inLoop = false;

    int totalExtracted = 0;
    int zeroCommands = 0;
    int unknownCommands = 0;  // ← NEW: Commands NOT in expected list
    int duplicatesInLoop = 0;
    int commandsBeforeFirstLoop = 0;
    int incompleteLoops = 0;

    for (int frameIdx = 0; frameIdx < frames.size(); ++frameIdx)
    {
        const QByteArray &frame = frames.at(frameIdx);

        // ── Extract and validate command ──────────────────────────────────────
        QByteArray cmd = extractCommand(frame);

        if (cmd.isEmpty())
        {
            continue;
        }

        // ── Filter 1: Discard all-zero commands ──────────────────────────────
        if (isZeroCommand(cmd))
        {
            zeroCommands++;
            continue;
        }

        totalExtracted++;

        // ══════════════════════════════════════════════════════════════════════
        // Filter 2: Discard commands NOT in expected list
        // ══════════════════════════════════════════════════════════════════════
        if (!expectedSet.contains(cmd))
        {
            unknownCommands++;

            // Log first 10 unknown commands for debugging
            if (unknownCommands <= 10)
            {
                qDebug() << QString("  ⚠ UNKNOWN command at frame %1 (filtered out): %2")
                                .arg(QString::number(frameIdx + 1))
                                .arg(QString::fromLatin1(cmd.toHex(static_cast<char>(' ')).toUpper()));
            }

            continue;  // ← Skip this command entirely
        }

        // ── Detect loop start ─────────────────────────────────────────────────
        if (cmd == loopStart)
        {
            if (inLoop && !currentLoop.isEmpty())
            {
                qDebug() << QString("  ⚠ Discarding incomplete loop at frame %1 (%2 commands)")
                                .arg(QString::number(frameIdx + 1))
                                .arg(QString::number(currentLoop.size()));
                incompleteLoops++;
            }

            currentLoop.clear();
            seenInLoop.clear();
            inLoop = true;

            qDebug() << QString("  ✓ Loop %1 START at frame %2")
                            .arg(QString::number(loops.size() + 1))
                            .arg(QString::number(frameIdx + 1));
        }

        // ── Track commands before first loop ──────────────────────────────────
        if (!inLoop)
        {
            commandsBeforeFirstLoop++;
            continue;
        }

        // ── Duplicate suppression within loop ────────────────────────────────
        if (seenInLoop.contains(cmd))
        {
            duplicatesInLoop++;
            continue;
        }

        seenInLoop.insert(cmd);
        currentLoop.append(cmd);

        // ── Detect loop end ───────────────────────────────────────────────────
        if (cmd == loopEnd)
        {
            qDebug() << QString("  ✓ Loop %1 END at frame %2 (%3 unique commands)")
                            .arg(QString::number(loops.size() + 1))
                            .arg(QString::number(frameIdx + 1))
                            .arg(QString::number(currentLoop.size()));

            loops.append(currentLoop);
            currentLoop.clear();
            seenInLoop.clear();
            inLoop = false;
        }
    }

    // ── Discard any trailing incomplete loop ─────────────────────────────────
    if (inLoop && !currentLoop.isEmpty())
    {
        qDebug() << QString("  ⚠ Trailing incomplete loop discarded (%1 commands)")
                        .arg(QString::number(currentLoop.size()));
        incompleteLoops++;
    }

    qDebug() << "\n" << QString("=").repeated(70);
    qDebug() << fileLabel << "- Loop Extraction Complete (STRICT MODE)";
    qDebug() << QString("  Total frames processed    : %1").arg(QString::number(frames.size()));
    qDebug() << QString("  Commands extracted        : %1").arg(QString::number(totalExtracted));
    qDebug() << QString("  Zero commands filtered    : %1").arg(QString::number(zeroCommands));
    qDebug() << QString("  UNKNOWN commands filtered : %1  ← NOT in expected list")
                    .arg(QString::number(unknownCommands));
    qDebug() << QString("  Duplicates within loops   : %1").arg(QString::number(duplicatesInLoop));
    qDebug() << QString("  Commands before first loop: %1").arg(QString::number(commandsBeforeFirstLoop));
    qDebug() << QString("  Incomplete loops discarded: %1").arg(QString::number(incompleteLoops));
    qDebug() << QString("  ✓ Complete loops found    : %1").arg(QString::number(loops.size()));
    qDebug() << QString("=").repeated(70) << "\n";

    return loops;
}
// ─────────────────────────────────────────────────────────────────────────────
// compareOneLoop
// ─────────────────────────────────────────────────────────────────────────────
LoopResult DataCompare::compareOneLoop(int                      loopNumber,
                                        const QList<QByteArray> &cmdsFile1,
                                        const QList<QByteArray> &cmdsFile2) const
{
    LoopResult r;
    r.loopNumber    = loopNumber;
    r.totalExpected = m_expectedCommands.size();
    r.matchedBoth      = 0;
    r.matchedFile1Only = 0;
    r.matchedFile2Only = 0;
    r.missedBoth       = 0;

    QSet<QByteArray> set1(cmdsFile1.begin(), cmdsFile1.end());
    QSet<QByteArray> set2(cmdsFile2.begin(), cmdsFile2.end());
    QSet<QByteArray> expectedSet(m_expectedCommands.begin(), m_expectedCommands.end());

    for (int i = 0; i < m_expectedCommands.size(); ++i)
    {
        const QByteArray &exp = m_expectedCommands.at(i);

        bool inF1 = set1.contains(exp);
        bool inF2 = set2.contains(exp);

        MatchSource src = NO_MATCH;

        if      (inF1 && inF2) { src = MATCH_BOTH;  ++r.matchedBoth;      }
        else if (inF1)          { src = MATCH_FILE1; ++r.matchedFile1Only; }
        else if (inF2)          { src = MATCH_FILE2; ++r.matchedFile2Only; }
        else                    { src = NO_MATCH;    ++r.missedBoth;       }

        r.commandMatchSource[i] = src;
    }

    for (const QByteArray &cmd : cmdsFile1)
        if (!expectedSet.contains(cmd) && !r.extraInFile1.contains(cmd))
            r.extraInFile1.append(cmd);

    for (const QByteArray &cmd : cmdsFile2)
        if (!expectedSet.contains(cmd) && !r.extraInFile2.contains(cmd))
            r.extraInFile2.append(cmd);

    r.isPerfect = (r.missedBoth == 0);

    int totalMatched = r.matchedBoth + r.matchedFile1Only + r.matchedFile2Only;
    r.matchPercent   = r.totalExpected > 0
                       ? (totalMatched * 100.0 / r.totalExpected) : 0.0;

    return r;
}

// ─────────────────────────────────────────────────────────────────────────────
// startCompare
// ─────────────────────────────────────────────────────────────────────────────
void DataCompare::startCompare()
{
    if (m_expectedCommands.isEmpty())
    {
        emit errorOccurred("Load expected commands file first");
        return;
    }

    bool has1  = !m_receivedFrames1.isEmpty();
    bool has2  = !m_receivedFrames2.isEmpty();
    bool hasSingle = !m_receivedFrames.isEmpty();

    if (has1 && has2)
        startDualFileCompare();
    else if (hasSingle || has1 || has2)
        startSingleFileCompare();
    else
        emit errorOccurred("Load at least one received file");
}

void DataCompare::startSingleFileCompare()
{
    if (m_receivedFrames.isEmpty())
    {
        if (!m_receivedFrames1.isEmpty())
            m_receivedFrames = m_receivedFrames1;
        else if (!m_receivedFrames2.isEmpty())
            m_receivedFrames = m_receivedFrames2;
    }

    if (m_receivedFrames.isEmpty())
    {
        emit errorOccurred("No received data loaded");
        return;
    }

    m_running = true;
    m_result  = CompareResult();
    m_result.isDualFileMode = false;

    QTimer::singleShot(100, this, &DataCompare::processSingleFileComparison);
}

void DataCompare::startDualFileCompare()
{
    if (m_receivedFrames1.isEmpty() || m_receivedFrames2.isEmpty())
    {
        emit errorOccurred("Load both received files for dual-file comparison");
        return;
    }

    m_running = true;
    m_result  = CompareResult();
    m_result.isDualFileMode = true;

    QTimer::singleShot(100, this, &DataCompare::processDualFileComparison);
}

void DataCompare::stopCompare() { m_running = false; }


// ─────────────────────────────────────────────────────────────────────────────
// processSingleFileComparison
// ─────────────────────────────────────────────────────────────────────────────
void DataCompare::processSingleFileComparison()
{
    QElapsedTimer timer;
    timer.start();

    qDebug() << "====================================================";
    qDebug() << "SINGLE-FILE COMPARE STARTED";
    qDebug() << "  Expected commands  :" << m_expectedCommands.size();
    qDebug() << "  Received frames    :" << m_receivedFrames.size();
    qDebug() << "  Loop START command :"
             << QString::fromLatin1(
                    m_expectedCommands.first().toHex(static_cast<char>(' ')).toUpper());
    qDebug() << "  Loop END command   :"
             << QString::fromLatin1(
                    m_expectedCommands.last().toHex(static_cast<char>(' ')).toUpper());
    qDebug() << "====================================================";

    emit progressUpdate(0, 1, "Extracting loops...");

    QVector<QList<QByteArray>> loops =
        extractLoopsFromFrames(m_receivedFrames, "Single File");

    int totalLoops = loops.size();
    m_result.totalLoops    = totalLoops;
    m_result.loopsInFile1  = totalLoops;
    m_result.loopsInFile2  = 0;
    m_result.completeLoops = 0;
    m_result.partialLoops  = 0;

    int aggMatchedBoth = 0, aggFile1 = 0, aggFile2 = 0, aggMissed = 0, aggExpected = 0;

    for (int i = 0; i < totalLoops; ++i)
    {
        if (!m_running) break;

        LoopResult lr = compareOneLoop(i + 1, loops.at(i), QList<QByteArray>());
        m_result.loopResults.append(lr);

        if (lr.isPerfect) ++m_result.completeLoops;
        else              ++m_result.partialLoops;

        aggMatchedBoth += lr.matchedBoth;
        aggFile1       += lr.matchedFile1Only;
        aggFile2       += lr.matchedFile2Only;
        aggMissed      += lr.missedBoth;
        aggExpected    += lr.totalExpected;

        QString status = lr.isPerfect ? "PASS" : "FAIL";
        int totalMatched = lr.matchedBoth + lr.matchedFile1Only + lr.matchedFile2Only;

        qDebug() << QString("Loop %1: %2  matched %3/%4  missed %5  extra %6")
                        .arg(QString::number(i + 1))
                        .arg(status)
                        .arg(QString::number(totalMatched))
                        .arg(QString::number(lr.totalExpected))
                        .arg(QString::number(lr.missedBoth))
                        .arg(QString::number(lr.extraInFile1.size()));

        emit loopFound(i + 1,
                       lr.matchedBoth,
                       lr.matchedFile1Only,
                       lr.matchedFile2Only,
                       lr.missedBoth,
                       lr.totalExpected);

        emit progressUpdate(i + 1, totalLoops,
                            QString("Loop %1 / %2")
                                .arg(QString::number(i + 1))
                                .arg(QString::number(totalLoops)));
        QApplication::processEvents();
    }

    m_result.totalExpected       = aggExpected;
    m_result.totalMatchedBoth    = aggMatchedBoth;
    m_result.totalMatchedFile1Only = aggFile1;
    m_result.totalMatchedFile2Only = aggFile2;
    m_result.totalMissedBoth     = aggMissed;

    int aggMatched = aggMatchedBoth + aggFile1 + aggFile2;
    m_result.matchPercentage = aggExpected > 0
                               ? (aggMatched * 100.0 / aggExpected) : 0.0;
    m_result.processingTimeMs = timer.elapsed();

    buildSummary(totalLoops, 0);

    m_running = false;
    emit progressUpdate(totalLoops, totalLoops, "Complete");
    emit compareComplete(m_result);
}
// ─────────────────────────────────────────────────────────────────────────────
// processDualFileComparison
// ─────────────────────────────────────────────────────────────────────────────
// ─────────────────────────────────────────────────────────────────────────────
// processDualFileComparison
// ─────────────────────────────────────────────────────────────────────────────
void DataCompare::processDualFileComparison()
{
    QElapsedTimer timer;
    timer.start();

    qDebug() << "====================================================";
    qDebug() << "DUAL-FILE COMPARE STARTED";
    qDebug() << "  Expected commands  :" << m_expectedCommands.size();
    qDebug() << "  File 1 frames      :" << m_receivedFrames1.size();
    qDebug() << "  File 2 frames      :" << m_receivedFrames2.size();
    qDebug() << "  Loop START command :"
             << QString::fromLatin1(
                    m_expectedCommands.first().toHex(static_cast<char>(' ')).toUpper());
    qDebug() << "  Loop END command   :"
             << QString::fromLatin1(
                    m_expectedCommands.last().toHex(static_cast<char>(' ')).toUpper());
    qDebug() << "====================================================";

    emit progressUpdate(0, 100, "Extracting loops...");

    QVector<QList<QByteArray>> loops1 =
        extractLoopsFromFrames(m_receivedFrames1, "FILE 1");
    QVector<QList<QByteArray>> loops2 =
        extractLoopsFromFrames(m_receivedFrames2, "FILE 2");

    int maxLoops = qMax(loops1.size(), loops2.size());

    m_result.totalLoops   = maxLoops;
    m_result.loopsInFile1 = loops1.size();
    m_result.loopsInFile2 = loops2.size();
    m_result.completeLoops = 0;
    m_result.partialLoops  = 0;

    qDebug() << "Loops detected – File1:" << loops1.size()
             << "  File2:" << loops2.size()
             << "  Will compare:" << maxLoops;

    int aggMatchedBoth = 0, aggFile1 = 0, aggFile2 = 0,
        aggMissed = 0, aggExpected = 0;

    for (int i = 0; i < maxLoops; ++i)
    {
        if (!m_running) break;

        const QList<QByteArray> &c1 = (i < loops1.size())
                                      ? loops1.at(i) : QList<QByteArray>();
        const QList<QByteArray> &c2 = (i < loops2.size())
                                      ? loops2.at(i) : QList<QByteArray>();

        LoopResult lr = compareOneLoop(i + 1, c1, c2);
        m_result.loopResults.append(lr);

        if (lr.isPerfect) ++m_result.completeLoops;
        else              ++m_result.partialLoops;

        aggMatchedBoth += lr.matchedBoth;
        aggFile1       += lr.matchedFile1Only;
        aggFile2       += lr.matchedFile2Only;
        aggMissed      += lr.missedBoth;
        aggExpected    += lr.totalExpected;

        QString status   = lr.isPerfect ? "PASS" : "FAIL";
        int totalMatched = lr.matchedBoth + lr.matchedFile1Only + lr.matchedFile2Only;

        qDebug() << "\n" << QString("=").repeated(60);
        qDebug() << QString("Loop %1 : %2   matched %3/%4  (%5%)")
                        .arg(QString::number(i + 1))
                        .arg(status)
                        .arg(QString::number(totalMatched))
                        .arg(QString::number(lr.totalExpected))
                        .arg(QString::number(lr.matchPercent, 'f', 1));
        qDebug() << QString("  BOTH     : %1").arg(QString::number(lr.matchedBoth));
        qDebug() << QString("  File1only: %1").arg(QString::number(lr.matchedFile1Only));
        qDebug() << QString("  File2only: %1").arg(QString::number(lr.matchedFile2Only));
        qDebug() << QString("  MISSED   : %1").arg(QString::number(lr.missedBoth));

        if (lr.missedBoth > 0)
        {
            qDebug() << "  -- MISSED IN BOTH --";
            for (auto it = lr.commandMatchSource.constBegin();
                 it != lr.commandMatchSource.constEnd(); ++it)
            {
                if (it.value() == NO_MATCH)
                {
                    qDebug() << QString("    Cmd[%1]: %2")
                                    .arg(QString::number(it.key() + 1))
                                    .arg(QString::fromLatin1(
                                        m_expectedCommands.at(it.key())
                                            .toHex(static_cast<char>(' ')).toUpper()));
                }
            }
        }
        qDebug() << QString("=").repeated(60);

        emit loopFound(i + 1,
                       lr.matchedBoth,
                       lr.matchedFile1Only,
                       lr.matchedFile2Only,
                       lr.missedBoth,
                       lr.totalExpected);

        int progress = ((i + 1) * 100) / maxLoops;
        emit progressUpdate(progress, 100,
                            QString("Loop %1 / %2")
                                .arg(QString::number(i + 1))
                                .arg(QString::number(maxLoops)));
        QApplication::processEvents();
    }

    m_result.totalExpected         = aggExpected;
    m_result.totalMatchedBoth      = aggMatchedBoth;
    m_result.totalMatchedFile1Only = aggFile1;
    m_result.totalMatchedFile2Only = aggFile2;
    m_result.totalMissedBoth       = aggMissed;

    int aggMatched = aggMatchedBoth + aggFile1 + aggFile2;
    m_result.matchPercentage  = aggExpected > 0
                                ? (aggMatched * 100.0 / aggExpected) : 0.0;
    m_result.processingTimeMs = timer.elapsed();

    buildSummary(loops1.size(), loops2.size());

    m_running = false;
    emit progressUpdate(100, 100, "Complete");
    emit compareComplete(m_result);
}
// ─────────────────────────────────────────────────────────────────────────────
// buildSummary
// ─────────────────────────────────────────────────────────────────────────────
void DataCompare::buildSummary(int loops1Count, int loops2Count)
{
    QString L1 = QString("=").repeated(70);
    QString L2 = QString("-").repeated(70);

    int aggMatched = m_result.totalMatchedBoth
                   + m_result.totalMatchedFile1Only
                   + m_result.totalMatchedFile2Only;

    QString mode = m_result.isDualFileMode ? "DUAL-FILE" : "SINGLE-FILE";

    m_result.summary = QString(
        "%1\n"
        "%2 COMPARISON COMPLETE\n"
        "%3\n"
        "Files Compared:\n"
        "  File 1 : %4 loops\n"
        "  File 2 : %5 loops\n"
        "%6\n"
        "Loop Statistics:\n"
        "  Total Loops   : %7\n"
        "  PASS (all cmd found in ≥1 file) : %8\n"
        "  FAIL (at least 1 cmd missed both): %9\n"
        "%10\n"
        "Overall Command Match:\n"
        "  Total Expected        : %11\n"
        "  Matched in BOTH files : %12\n"
        "  File 1 only recovered : %13\n"
        "  File 2 only recovered : %14\n"
        "  Missed in BOTH (FAIL) : %15\n"
        "  Total Matched         : %16 / %17  (%18%)\n"
        "%19\n"
        "Processing Time : %20 ms\n"
        "%21")
        .arg(L1)
        .arg(mode)
        .arg(L1)
        .arg(QString::number(loops1Count))
        .arg(QString::number(loops2Count))
        .arg(L2)
        .arg(QString::number(m_result.totalLoops))
        .arg(QString::number(m_result.completeLoops))
        .arg(QString::number(m_result.partialLoops))
        .arg(L2)
        .arg(QString::number(m_result.totalExpected))
        .arg(QString::number(m_result.totalMatchedBoth))
        .arg(QString::number(m_result.totalMatchedFile1Only))
        .arg(QString::number(m_result.totalMatchedFile2Only))
        .arg(QString::number(m_result.totalMissedBoth))
        .arg(QString::number(aggMatched))
        .arg(QString::number(m_result.totalExpected))
        .arg(QString::number(m_result.matchPercentage, 'f', 2))
        .arg(L2)
        .arg(QString::number(m_result.processingTimeMs))
        .arg(L1);

    qDebug() << "\n" << m_result.summary;
}

// ─────────────────────────────────────────────────────────────────────────────
// saveCompareLog
// ─────────────────────────────────────────────────────────────────────────────
// ─────────────────────────────────────────────────────────────────────────────
// saveCompareLog
// ─────────────────────────────────────────────────────────────────────────────
bool DataCompare::saveCompareLog(const QString &filePath, QString &error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        error = "Cannot write to file: " + filePath;
        return false;
    }

    QTextStream out(&file);
    out.setCodec("UTF-8");

    QString L1 = QString("=").repeated(80);
    QString L2 = QString("-").repeated(80);

    // Header
    out << L1 << "\n";
    out << (m_result.isDualFileMode ? "DUAL-FILE" : "SINGLE-FILE")
        << " DATA COMPARE LOG\n";
    out << L1 << "\n";
    out << "Generated     : "
        << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n";
    out << "Expected cmds : " << m_expectedCommands.size() << "\n";
    out << "File 1 frames : " << m_receivedFrames1.size() << "\n";
    out << "File 2 frames : " << m_receivedFrames2.size() << "\n";
    out << L2 << "\n\n";

    // Summary
    out << m_result.summary << "\n\n";

    // Expected commands list
    out << L1 << "\n";
    out << "ALL EXPECTED COMMANDS\n";
    out << L1 << "\n";
    for (int i = 0; i < m_expectedCommands.size(); ++i)
    {
        out << QString("  Cmd[%1]: %2\n")
                   .arg(QString::number(i + 1))
                   .arg(QString::fromLatin1(
                       m_expectedCommands.at(i).toHex(static_cast<char>(' ')).toUpper()));
    }
    out << "\n";

    // Per-loop detail
    out << L1 << "\n";
    out << "DETAILED LOOP RESULTS\n";
    out << L1 << "\n\n";

    for (const LoopResult &lr : m_result.loopResults)
    {
        int totalMatched = lr.matchedBoth + lr.matchedFile1Only + lr.matchedFile2Only;
        QString status   = lr.isPerfect ? "PASS" : "FAIL";

        out << L1 << "\n";
        out << QString("Loop %1 : %2  |  Matched %3 / %4  (%5%)\n")
                   .arg(QString::number(lr.loopNumber))
                   .arg(status)
                   .arg(QString::number(totalMatched))
                   .arg(QString::number(lr.totalExpected))
                   .arg(QString::number(lr.matchPercent, 'f', 1));
        out << L1 << "\n";

        out << QString("  Matched in BOTH files : %1\n")
                   .arg(QString::number(lr.matchedBoth));
        out << QString("  File 1 only recovered : %1\n")
                   .arg(QString::number(lr.matchedFile1Only));
        out << QString("  File 2 only recovered : %1\n")
                   .arg(QString::number(lr.matchedFile2Only));
        out << QString("  Missed in BOTH (FAIL) : %1\n")
                   .arg(QString::number(lr.missedBoth));
        out << QString("  Extra in File 1       : %1\n")
                   .arg(QString::number(lr.extraInFile1.size()));
        out << QString("  Extra in File 2       : %1\n\n")
                   .arg(QString::number(lr.extraInFile2.size()));

        out << L2 << "\n";
        out << "  COMMAND-BY-COMMAND STATUS\n";
        out << L2 << "\n";

        for (int i = 0; i < m_expectedCommands.size(); ++i)
        {
            MatchSource src = lr.commandMatchSource.value(i, NO_MATCH);
            QString symbol, srcStr;

            switch (src)
            {
                case MATCH_BOTH:
                    symbol = "[OK]"; srcStr = "BOTH FILES";      break;
                case MATCH_FILE1:
                    symbol = "[F1]"; srcStr = "FILE 1 ONLY";     break;
                case MATCH_FILE2:
                    symbol = "[F2]"; srcStr = "FILE 2 ONLY";     break;
                default:
                    symbol = "[XX]"; srcStr = "MISSED IN BOTH";  break;
            }

            out << QString("  %1 Cmd[%2]: %3  –  %4\n")
                       .arg(symbol)
                       .arg(QString::number(i + 1))
                       .arg(QString::fromLatin1(
                           m_expectedCommands.at(i).toHex(static_cast<char>(' ')).toUpper()))
                       .arg(srcStr);
        }

        if (!lr.extraInFile1.isEmpty())
        {
            out << "\n" << L2 << "\n";
            out << QString("  EXTRA IN FILE 1 (%1 commands)\n")
                       .arg(QString::number(lr.extraInFile1.size()));
            out << L2 << "\n";
            for (int i = 0; i < lr.extraInFile1.size(); ++i)
            {
                out << QString("  Extra[%1]: %2\n")
                           .arg(QString::number(i + 1))
                           .arg(QString::fromLatin1(
                               lr.extraInFile1.at(i).toHex(static_cast<char>(' ')).toUpper()));
            }
        }

        if (!lr.extraInFile2.isEmpty())
        {
            out << "\n" << L2 << "\n";
            out << QString("  EXTRA IN FILE 2 (%1 commands)\n")
                       .arg(QString::number(lr.extraInFile2.size()));
            out << L2 << "\n";
            for (int i = 0; i < lr.extraInFile2.size(); ++i)
            {
                out << QString("  Extra[%1]: %2\n")
                           .arg(QString::number(i + 1))
                           .arg(QString::fromLatin1(
                               lr.extraInFile2.at(i).toHex(static_cast<char>(' ')).toUpper()));
            }
        }

        out << "\n";
    }

    file.close();
    error = "Log saved successfully: " + filePath;
    return true;
}
