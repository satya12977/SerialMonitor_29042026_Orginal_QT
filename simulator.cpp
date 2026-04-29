// simulator.cpp
#include "simulator.h"
#include "compat.h"
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QDateTime>
#include <QDebug>

// ═══════════════════════════════════════════════════════════
//  CONSTRUCTOR
// ═══════════════════════════════════════════════════════════

Simulator::Simulator(QObject *parent)
    : QObject(parent)
    , m_timer(new QTimer(this))
    , m_currentCmdIndex(0)
    , m_currentRepeatCount(0)
    , m_interval(DEFAULT_INTERVAL_MS)
    , m_defaultRepeatCount(DEFAULT_REPEAT_COUNT)
    , m_looping(true)
    , m_maxLoops(0)             // ADD THIS LINE
    , m_framesSent(0)
    , m_loopCount(0)
    , m_payloadPosition(16)
    , m_targetLoopMs(DEFAULT_TARGET_LOOP_MS)
    , m_framesPerLoop(0)
    , m_framesThisLoop(0)
    , m_timerIntervalMs(8)
    , m_burstSize(1)
    , m_lastLoopDuration(0.0)
    , m_correctionCounter(0)
{
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, &Simulator::onBurstTick);
}

Simulator::~Simulator()
{
    stop();
}

// ═══════════════════════════════════════════════════════════
//  TIMING CONFIGURATION
// ═══════════════════════════════════════════════════════════
// ADD THESE TWO FUNCTIONS HERE:
void Simulator::setMaxLoops(int loops)
{
    m_maxLoops = (loops < 0) ? 0 : loops;  // 0 or negative = infinite
}

int Simulator::maxLoops() const
{
    return m_maxLoops;
}
void Simulator::setTargetLoopDurationMs(int ms)
{
    m_targetLoopMs = (ms > 100) ? ms : 100;
}

int Simulator::targetLoopDurationMs() const
{
    return m_targetLoopMs;
}

double Simulator::lastLoopDuration() const
{
    return m_lastLoopDuration;
}

int Simulator::calculateFramesPerLoop() const
{
    int total = 0;
    for (int i = 0; i < m_commands.size(); ++i) {
        total += m_commands[i].repeatCount;
    }
    return total;
}

// ═══════════════════════════════════════════════════════════
//  BURST CALCULATION
//
//  320 cmds × 8 repeat = 2560 frames/loop
//  Target: 5625ms/loop
//  Ideal: 5625/2560 = 2.197ms (QTimer CANNOT do this!)
//
//  Fix: Timer=8ms, Burst=4 frames/tick
//       640 ticks × 8ms = 5120ms
//       Adaptive correction → 5.5-5.75s ✅
// ═══════════════════════════════════════════════════════════

void Simulator::recalculateBurst()
{
    m_framesPerLoop = calculateFramesPerLoop();

    if (m_framesPerLoop <= 0) {
        m_burstSize = 1;
        m_timerIntervalMs = 10;
        return;
    }

    double idealMs = static_cast<double>(m_targetLoopMs)
                     / m_framesPerLoop;

    const int MIN_RELIABLE_MS = 8;

    if (idealMs >= MIN_RELIABLE_MS) {
        // QTimer can handle it directly
        m_timerIntervalMs = static_cast<int>(idealMs);
        m_burstSize = 1;
    } else {
        // Burst mode needed
        m_timerIntervalMs = MIN_RELIABLE_MS;

        int totalTicks = m_targetLoopMs / m_timerIntervalMs;
        if (totalTicks < 1) totalTicks = 1;

        m_burstSize = m_framesPerLoop / totalTicks;
        if (m_burstSize < 1) m_burstSize = 1;

        // Fine-tune interval
        int ticksNeeded = (m_framesPerLoop + m_burstSize - 1) / m_burstSize;
        if (ticksNeeded > 0) {
            m_timerIntervalMs = m_targetLoopMs / ticksNeeded;
            if (m_timerIntervalMs < 1) m_timerIntervalMs = 1;
        }
    }
}

// ═══════════════════════════════════════════════════════════
//  START - No loop count needed, uses m_looping flag
// ═══════════════════════════════════════════════════════════

void Simulator::start()
{
    if (m_commands.isEmpty()) {
        emit errorOccurred("No commands to send");
        return;
    }

    m_currentCmdIndex    = 0;
    m_currentRepeatCount = 0;
    m_framesSent         = 0;
    m_loopCount          = 0;
    m_framesThisLoop     = 0;
    m_correctionCounter  = 0;

    recalculateBurst();

    int ticksPerLoop = (m_framesPerLoop + m_burstSize - 1) / m_burstSize;
    double expectedSec = (ticksPerLoop * m_timerIntervalMs) / 1000.0;

    qDebug() << "═══════════════════════════════════════════════";
    qDebug() << "SIMULATOR START";
    qDebug() << "  Commands       :" << m_commands.size();
    qDebug() << "  Repeat each    :" << m_defaultRepeatCount << "×";
    qDebug() << "  Frames per loop:" << m_framesPerLoop;

    // REPLACE THIS SECTION:
    if (m_maxLoops == 0) {
        qDebug() << "  Looping        : ∞ (forever, until stopped)";
    } else {
        qDebug() << "  Looping        :" << m_maxLoops << "loops";
    }

    qDebug() << "  Target/loop    :" << m_targetLoopMs << "ms";
    qDebug() << "  Timer interval :" << m_timerIntervalMs << "ms";
    qDebug() << "  Burst size     :" << m_burstSize << "frames/tick";
    qDebug() << "  Expected/loop  :" << expectedSec << "s";
    qDebug() << "═══════════════════════════════════════════════";

    m_totalElapsed.start();
    startNewLoop();

    emit simulationStarted();
    if (!m_commands.isEmpty()) {
        emit commandChanged(0, m_commands.size(), m_commands[0].label);
    }
}

void Simulator::startNewLoop()
{
    m_currentCmdIndex    = 0;
    m_currentRepeatCount = 0;
    m_framesThisLoop     = 0;
    m_correctionCounter  = 0;

    recalculateBurst();
    m_loopElapsed.start();
    m_timer->start(m_timerIntervalMs);
}

// ═══════════════════════════════════════════════════════════
//  STOP
// ═══════════════════════════════════════════════════════════

void Simulator::stop()
{
    if (m_timer->isActive()) {
        m_timer->stop();

        double totalSec = m_totalElapsed.elapsed() / 1000.0;

        qDebug() << "═══════════════════════════════════════════════";
        qDebug() << "SIMULATOR STOPPED";
        qDebug() << "  Total frames  :" << m_framesSent;
        qDebug() << "  Loops done    :" << m_loopCount;
        qDebug() << "  Total time    :" << totalSec << "s";
        if (m_loopCount > 0) {
            qDebug() << "  Avg per loop  :"
                     << totalSec / m_loopCount << "s";
        }
        qDebug() << "═══════════════════════════════════════════════";

        emit simulationStopped();
    }
}

// ═══════════════════════════════════════════════════════════
//  BURST TICK - Core engine
// ═══════════════════════════════════════════════════════════

void Simulator::onBurstTick()
{
    if (m_commands.isEmpty()) {
        stop();
        return;
    }

    // ═══ ADAPTIVE CORRECTION every ~80 frames ═══
    m_correctionCounter += m_burstSize;
    if (m_correctionCounter >= 80) {
        m_correctionCounter = 0;

        qint64 elapsedMs  = m_loopElapsed.elapsed();
        int    sent       = static_cast<int>(m_framesThisLoop);
        int    remaining  = m_framesPerLoop - sent;
        qint64 remainMs   = m_targetLoopMs - elapsedMs;

        if (remaining > 0 && remainMs > 10) {
            int remainTicks = remaining / m_burstSize;
            if (remainTicks < 1) remainTicks = 1;

            int corrected = static_cast<int>(remainMs / remainTicks);
            corrected = qBound(1, corrected, 50);

            if (qAbs(corrected - m_timerIntervalMs) > 1) {
                m_timerIntervalMs = corrected;
                m_timer->setInterval(m_timerIntervalMs);
            }
        } else if (remaining > 0 && remainMs <= 0) {
            // Running behind - maximum speed
            m_timerIntervalMs = 1;
            m_burstSize = qMin(remaining, 20);
            m_timer->setInterval(m_timerIntervalMs);
        }
    }

    // ═══ SEND BURST ═══
    for (int b = 0; b < m_burstSize; ++b) {

        // ═══ CHECK LOOP COMPLETE ═══
        if (m_framesThisLoop >= static_cast<quint64>(m_framesPerLoop)) {

            m_timer->stop();
            m_lastLoopDuration = m_loopElapsed.elapsed() / 1000.0;
            m_loopCount++;

            bool inRange = (m_lastLoopDuration >= 5.5
                            && m_lastLoopDuration <= 5.75);

            qDebug() << "Loop" << m_loopCount
                     << ":" << m_lastLoopDuration << "s"
                     << "(" << m_framesThisLoop << "frames)"
                     << (inRange ? "✅" : "⚠️");

            emit loopCompleted(static_cast<int>(m_loopCount),
                               m_lastLoopDuration);
            emit timingReport(static_cast<int>(m_loopCount),
                              m_lastLoopDuration,
                              m_targetLoopMs / 1000.0,
                              static_cast<int>(m_framesThisLoop));

            // ═══ CONTINUE OR STOP? ═══
            // CHECK: maxLoops=0 means forever, otherwise check count
            bool shouldContinue = (m_maxLoops == 0) ||
                                  (m_loopCount < static_cast<quint64>(m_maxLoops));

            if (shouldContinue) {
                // Continue next loop
                startNewLoop();
                emit commandChanged(0, m_commands.size(),
                                    m_commands[0].label);
            } else {
                // Reached max loops
                qDebug() << "═══ Target loops reached:" << m_loopCount << "═══";
                emit simulationStopped();
            }
            return;
        }

        // ═══ SEND ONE FRAME ═══
        const SimCommand &cmd = m_commands[m_currentCmdIndex];

        emit frameGenerated(cmd.fullFrame26Bytes);
        m_framesSent++;
        m_framesThisLoop++;

        m_currentRepeatCount++;

        // Throttled progress
        if (m_framesThisLoop % 50 == 0) {
            emit progressUpdate(m_currentCmdIndex, m_commands.size(),
                                m_currentRepeatCount, cmd.repeatCount);
        }

        // Advance repeat / command
        if (m_currentRepeatCount >= cmd.repeatCount) {
            m_currentRepeatCount = 0;
            m_currentCmdIndex++;

            if (m_currentCmdIndex < m_commands.size()) {
                if (m_currentCmdIndex % 40 == 0) {
                    emit commandChanged(m_currentCmdIndex, m_commands.size(),
                                        m_commands[m_currentCmdIndex].label);
                }
            }
        }
    }
}

// ═══════════════════════════════════════════════════════════
//  GENERATE COMMANDS
// ═══════════════════════════════════════════════════════════

void Simulator::generateCommands(int count, int repeatCount)
{
    if (count <= 0) return;
    clearCommands();

    int rep = (repeatCount > 0) ? repeatCount : m_defaultRepeatCount;

    for (int i = 0; i < count; ++i) {
        QByteArray payload = generateUniquePayload(i);
        QString label = QString("CMD%1").arg(i + 1);
        addCommandFromPayload(payload, rep, label);
    }

    m_framesPerLoop = calculateFramesPerLoop();

    qDebug() << "Generated" << count << "× " << rep
             << "=" << m_framesPerLoop << "frames/loop";

    emit commandsGenerated(count);
}

QByteArray Simulator::generateUniquePayload(int index)
{
    QByteArray payload(8, 0x00);
    payload[0] = 0x08;
    payload[1] = static_cast<char>(index & 0xFF);
    payload[2] = static_cast<char>((index >> 8) & 0xFF);
    payload[3] = static_cast<char>((~index) & 0xFF);
    payload[4] = static_cast<char>((index * 3) & 0xFF);
    payload[5] = static_cast<char>((index * 7) & 0xFF);
    payload[6] = static_cast<char>((index * 11) & 0xFF);
    payload[7] = static_cast<char>((index * 13) & 0xFF);
    return payload;
}

// ═══════════════════════════════════════════════════════════
//  FRAME UTILITIES
// ═══════════════════════════════════════════════════════════

bool Simulator::parseHexString(const QString &hexStr, QByteArray &outBytes,
                                QString &error)
{
    QStringList parts = hexStr.trimmed().split(
        QRegularExpression("[\\s,;]+"), SKIP_EMPTY_PARTS);
    if (parts.isEmpty()) {
        error = "Empty hex string";
        return false;
    }

    outBytes.clear();
    for (int i = 0; i < parts.size(); ++i) {
        bool ok;
        int val = parts[i].toInt(&ok, 16);
        if (!ok || val < 0 || val > 255) {
            error = QString("Invalid hex at %1: '%2'")
                        .arg(i + 1).arg(parts[i]);
            return false;
        }
        outBytes.append(static_cast<char>(val));
    }
    return true;
}

bool Simulator::validateFrame(const QByteArray &frame)
{
    if (frame.size() != FRAME_SIZE) return false;
    if (static_cast<quint8>(frame.at(0)) != START_BYTE_1) return false;
    if (static_cast<quint8>(frame.at(1)) != START_BYTE_2) return false;
    if (static_cast<quint8>(frame.at(FRAME_SIZE - 1)) != END_BYTE) return false;
    return true;
}

void Simulator::setPayloadPosition(int startByte)
{
    m_payloadPosition = startByte - 1;
    m_payloadPosition = qBound(2, m_payloadPosition, 17);
}

int Simulator::payloadPosition() const
{
    return m_payloadPosition + 1;
}

QByteArray Simulator::createFrameWithPayload(const QByteArray &payload,
                                              int position)
{
    QByteArray frame(FRAME_SIZE, 0x00);
    frame[0] = static_cast<char>(START_BYTE_1);
    frame[1] = static_cast<char>(START_BYTE_2);
    frame[FRAME_SIZE - 1] = static_cast<char>(END_BYTE);

    for (int i = 0; i < payload.size()
         && (position + i) < (FRAME_SIZE - 1); ++i) {
        frame[position + i] = payload.at(i);
    }
    return frame;
}

// ═══════════════════════════════════════════════════════════
//  COMMAND MANAGEMENT
// ═══════════════════════════════════════════════════════════

void Simulator::addCommandFromPayload(const QByteArray &payload8,
                                       int repeatCount,
                                       const QString &label)
{
    SimCommand cmd;
    cmd.payload8Bytes    = payload8;
    cmd.fullFrame26Bytes = createFrameWithPayload(payload8, m_payloadPosition);
    cmd.repeatCount      = (repeatCount > 0) ? repeatCount : m_defaultRepeatCount;
    cmd.label = label.isEmpty()
                    ? QString("CMD%1").arg(m_commands.size() + 1)
                    : label;
    m_commands.append(cmd);
}

void Simulator::addCommandFromFullFrame(const QByteArray &frame26,
                                         int repeatCount,
                                         const QString &label)
{
    if (frame26.size() != FRAME_SIZE) {
        qDebug() << "Invalid frame size" << frame26.size();
        return;
    }

    SimCommand cmd;
    cmd.fullFrame26Bytes = frame26;
    if (frame26.size() >= m_payloadPosition + 8)
        cmd.payload8Bytes = frame26.mid(m_payloadPosition, 8);
    else
        cmd.payload8Bytes = frame26.mid(2, 8);

    cmd.repeatCount = (repeatCount > 0) ? repeatCount : m_defaultRepeatCount;
    cmd.label = label.isEmpty()
                    ? QString("CMD%1").arg(m_commands.size() + 1)
                    : label;
    m_commands.append(cmd);
}

void Simulator::setCommands(const QList<SimCommand> &commands)
{
    m_commands = commands;
    m_currentCmdIndex = 0;
    m_currentRepeatCount = 0;
}

void Simulator::clearCommands()
{
    m_commands.clear();
    m_currentCmdIndex = 0;
    m_currentRepeatCount = 0;
}

int Simulator::commandCount() const { return m_commands.size(); }
QList<Simulator::SimCommand> Simulator::commands() const { return m_commands; }

void Simulator::setInterval(int ms)
{
    m_interval = (ms < 1) ? 1 : ms;
    if (m_timer->isActive())
        m_timer->setInterval(m_interval);
}

int Simulator::interval() const { return m_interval; }
bool Simulator::isRunning() const { return m_timer->isActive(); }
void Simulator::setLooping(bool loop) { m_looping = loop; }
bool Simulator::isLooping() const { return m_looping; }

void Simulator::setRepeatCount(int count)
{
    m_defaultRepeatCount = (count > 0) ? count : DEFAULT_REPEAT_COUNT;
}

int Simulator::repeatCount() const { return m_defaultRepeatCount; }
quint64 Simulator::framesSent() const { return m_framesSent; }
quint64 Simulator::loopCount() const { return m_loopCount; }
int Simulator::currentCommandIndex() const { return m_currentCmdIndex; }
int Simulator::currentRepeatIndex() const { return m_currentRepeatCount; }

// ═══════════════════════════════════════════════════════════
//  FILE OPERATIONS
// ═══════════════════════════════════════════════════════════

bool Simulator::loadFromFile(const QString &filePath, QString &error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        error = "Cannot open: " + filePath;
        return false;
    }

    clearCommands();
    QTextStream in(&file);
    int loaded = 0, skipped = 0;

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')
            || line.startsWith("//"))
            continue;

        QString label, hexPart;
        int repeat = m_defaultRepeatCount;

        QStringList colonParts = line.split(':', KEEP_EMPTY_PARTS);
        if (colonParts.size() >= 3) {
            label   = colonParts[0].trimmed();
            hexPart = colonParts[1].trimmed();
            bool ok;
            int r = colonParts[2].trimmed().toInt(&ok);
            if (ok && r > 0) repeat = r;
        } else if (colonParts.size() == 2) {
            bool isNum;
            int r = colonParts[1].trimmed().toInt(&isNum);
            if (isNum && r > 0) {
                hexPart = colonParts[0].trimmed();
                repeat  = r;
            } else {
                label   = colonParts[0].trimmed();
                hexPart = colonParts[1].trimmed();
            }
        } else {
            hexPart = line;
        }

        if (hexPart.isEmpty()) continue;

        QByteArray bytes;
        QString parseErr;
        if (!parseHexString(hexPart, bytes, parseErr)) {
            skipped++;
            continue;
        }

        if (label.isEmpty())
            label = QString("CMD%1").arg(m_commands.size() + 1);

        if (bytes.size() == FRAME_SIZE) {
            bytes[0] = static_cast<char>(START_BYTE_1);
            bytes[1] = static_cast<char>(START_BYTE_2);
            bytes[FRAME_SIZE - 1] = static_cast<char>(END_BYTE);
            addCommandFromFullFrame(bytes, repeat, label);
            loaded++;
        } else if (bytes.size() == 8) {
            addCommandFromPayload(bytes, repeat, label);
            loaded++;
        } else if (bytes.size() < 8) {
            bytes.append(QByteArray(8 - bytes.size(), 0x00));
            addCommandFromPayload(bytes, repeat, label);
            loaded++;
        } else if (bytes.size() < FRAME_SIZE) {
            QByteArray full(FRAME_SIZE, 0x00);
            full[0] = static_cast<char>(START_BYTE_1);
            full[1] = static_cast<char>(START_BYTE_2);
            full[FRAME_SIZE - 1] = static_cast<char>(END_BYTE);
            for (int i = 0; i < bytes.size()
                 && (i + 2) < (FRAME_SIZE - 1); ++i)
                full[i + 2] = bytes[i];
            addCommandFromFullFrame(full, repeat, label);
            loaded++;
        } else {
            bytes = bytes.left(FRAME_SIZE);
            bytes[0] = static_cast<char>(START_BYTE_1);
            bytes[1] = static_cast<char>(START_BYTE_2);
            bytes[FRAME_SIZE - 1] = static_cast<char>(END_BYTE);
            addCommandFromFullFrame(bytes, repeat, label);
            loaded++;
        }
    }

    file.close();
    if (loaded > 0) {
        m_framesPerLoop = calculateFramesPerLoop();
        error = QString("Loaded %1 commands (%2 frames/loop)")
                    .arg(loaded).arg(m_framesPerLoop);
        return true;
    }
    error = QString("No valid commands (skipped %1)").arg(skipped);
    return false;
}

bool Simulator::saveToFile(const QString &filePath, QString &error) const
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        error = "Cannot write: " + filePath;
        return false;
    }

    QTextStream out(&file);
    out << "# Simulator Commands" << QT_ENDL;
    out << "# Generated: "
        << QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss")
        << QT_ENDL << QT_ENDL;

    for (int i = 0; i < m_commands.size(); ++i) {
        const SimCommand &cmd = m_commands[i];
        QString hex;
        for (int j = 0; j < cmd.fullFrame26Bytes.size(); ++j) {
            if (j > 0) hex += " ";
            hex += QString("%1").arg(
                static_cast<quint8>(cmd.fullFrame26Bytes.at(j)),
                2, 16, QChar('0')).toUpper();
        }
        out << cmd.label << " : " << hex
            << " : " << cmd.repeatCount << QT_ENDL;
    }

    file.close();
    return true;
}

bool Simulator::save26ByteFile(const QString &filePath,
                                QString &error) const
{
    if (m_commands.isEmpty()) {
        error = "No commands";
        return false;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        error = "Cannot write: " + filePath;
        return false;
    }

    QTextStream out(&file);
    for (int i = 0; i < m_commands.size(); ++i) {
        const SimCommand &cmd = m_commands[i];
        QString hex;
        for (int j = 0; j < cmd.fullFrame26Bytes.size(); ++j) {
            if (j > 0) hex += " ";
            hex += QString("%1").arg(
                static_cast<quint8>(cmd.fullFrame26Bytes.at(j)),
                2, 16, QChar('0')).toUpper();
        }
        out << hex << QT_ENDL;
    }

    file.close();
    error = QString("Saved %1 (26-byte)").arg(m_commands.size());
    return true;
}

bool Simulator::save8ByteFile(const QString &filePath,
                               QString &error) const
{
    if (m_commands.isEmpty()) {
        error = "No commands";
        return false;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        error = "Cannot write: " + filePath;
        return false;
    }

    QTextStream out(&file);
    for (int i = 0; i < m_commands.size(); ++i) {
        const SimCommand &cmd = m_commands[i];
        QString hex;
        for (int j = 0; j < cmd.payload8Bytes.size(); ++j) {
            if (j > 0) hex += " ";
            hex += QString("%1").arg(
                static_cast<quint8>(cmd.payload8Bytes.at(j)),
                2, 16, QChar('0')).toUpper();
        }
        out << hex << QT_ENDL;
    }

    file.close();
    error = QString("Saved %1 (8-byte)").arg(m_commands.size());
    return true;
}
