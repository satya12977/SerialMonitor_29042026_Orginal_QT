#include "rxcompareengine.h"
#include "commandmanager.h"
#include <QDebug>
#include <QDateTime>
#include <QFileInfo>
#include <QDir>
#include <QCoreApplication>


// ════════════════════════════════════════════════════════════════
// RX COMPARE ENGINE
// ════════════════════════════════════════════════════════════════
RxCompareEngine::RxCompareEngine(QObject *parent)
    : QObject(parent)
    , m_minRep(1)
    , m_maxRep(35)
    , m_running(false)
    , m_strictOrderMode(true)
    , m_currentLoop(0)
    , m_matchedCount(0)
    , m_totalFramesInLoop(0)
    , m_allMatched(false)
    , m_observedRepCount(0)
    , m_currentExpectedIndex(0)
    , m_totalLoops(0)
    , m_passedLoops(0)
    , m_failedLoops(0)
    , m_totalBytesReceived(0)
    , m_totalFramesReceived(0)
    , m_lastFrameCount(0)
    , m_currentDataRate(0.0)
    , m_peakDataRate(0.0)
    , m_avgDataRate(0.0)
    , m_framesSinceLastEmit(0)
    , m_rateUpdateTimer(nullptr)
    , m_maxBytesLimit(0)
    , m_maxFramesLimit(0)
    , m_maxFileSize(0)
    , m_maxDurationSeconds(0)
    , m_durationTimer(nullptr)
    , m_loggingEnabled(false)
    , m_logFileIndex(0)
    , m_currentFileSize(0)
    , m_maxBytesPerFile(0)
    , m_fileSplittingEnabled(false)
{
    m_rateUpdateTimer = new QTimer(this);
    connect(m_rateUpdateTimer, &QTimer::timeout,
            this, &RxCompareEngine::updateDataRate);
}

RxCompareEngine::~RxCompareEngine()
{
    stop();
    if (m_durationTimer) {
        m_durationTimer->stop();
        delete m_durationTimer;
    }
}



void RxCompareEngine::feedFrame(const QByteArray &frame26)
{
    if (!m_running || m_expectedCommands.isEmpty()) return;

    // ✅ FIX: Validate frame size
    if (frame26.size() != 26)
    {
        static int sizeWarnCount = 0;
        if (sizeWarnCount < 5)
        {
            qWarning() << "❌ feedFrame: Invalid size:"
                       << frame26.size();
            sizeWarnCount++;
        }
        return;
    }

    // Update statistics
    m_totalFramesReceived++;
    m_totalBytesReceived += frame26.size();

    // Extract and validate command
    QByteArray extracted = CommandManager::extractCommand(frame26);
    if (!isValidCommand(extracted)) return;

    m_totalFramesInLoop++;
    m_lastFrameTimer.restart();
    m_framesSinceLastEmit++;

    // ── STRICT ORDER MODE ──────────────────────────────────────
    if (m_strictOrderMode)
    {
        m_currentLoopData.append(extracted);
        bool isMatch = false;

        if (m_currentExpectedIndex < m_expectedCommands.size())
        {
            QByteArray expected = m_expectedCommands.at(m_currentExpectedIndex);

            if (extracted == expected)
            {
                isMatch = true;
                m_matchedCount++;
                m_matchedIndicesSet.insert(m_currentExpectedIndex);
                emit frameProcessed(frame26, extracted,m_currentExpectedIndex, true, false);
            }
            else
            {
                m_missedIndices.append(m_currentExpectedIndex);
                emit frameProcessed(frame26, extracted,
                                    m_currentExpectedIndex, false, false);
            }

            m_currentExpectedIndex++;

            if (m_currentExpectedIndex >= m_expectedCommands.size())
            {
                m_allMatched =
                        (m_matchedCount == m_expectedCommands.size());
                completeCurrentLoop();
                resetLoopState();
                return;
            }
        }
        else
        {
            completeCurrentLoop();
            resetLoopState();
            return;
        }

        if (m_framesSinceLastEmit >= SIGNAL_EMIT_INTERVAL)
        {
            emit statusUpdate(
                        QString("Loop %1 | Pos: %2/%3 | Match: %4")
                        .arg(m_currentLoop)
                        .arg(m_currentExpectedIndex)
                        .arg(m_expectedCommands.size())
                        .arg(m_matchedCount));
            m_framesSinceLastEmit = 0;
        }
    }
    // ── ANY ORDER MODE ────────────────────────────────────────
    else
    {
        bool isNewCommand = !m_seenCommandsInLoop.contains(extracted);
        m_seenCommandsInLoop.insert(extracted);

        bool foundMatch  = false;
        int  matchedIndex = -1;

        for (int i = 0; i < m_expectedCommands.size(); ++i)
        {
            if (extracted == m_expectedCommands.at(i))
            {
                foundMatch    = true;
                matchedIndex  = i;
                m_cmdRepeatCount[i]++;

                if (!m_matchedIndicesSet.contains(i))
                {
                    m_matchedIndicesSet.insert(i);
                    m_matchedCount++;
                }

                emit frameProcessed(frame26, extracted,
                                    matchedIndex, true, false);
                break;
            }
        }

        if (!foundMatch && isNewCommand)
        {
            emit frameProcessed(frame26, extracted, -1, false, false);
        }

        if (!m_allMatched &&
                m_matchedIndicesSet.size() >= m_expectedCommands.size())
        {
            m_allMatched        = true;
            m_observedRepCount  = m_maxRep;
            for (int i = 0; i < m_expectedCommands.size(); ++i)
            {
                if (m_cmdRepeatCount.contains(i))
                {
                    m_observedRepCount = qMin(m_observedRepCount,
                                              m_cmdRepeatCount[i]);
                }
            }
        }

        if (m_framesSinceLastEmit >= SIGNAL_EMIT_INTERVAL)
        {
            emit statusUpdate(
                        QString("Loop %1 | Match: %2/%3 | Rate: %4 fps")
                        .arg(m_currentLoop)
                        .arg(m_matchedCount)
                        .arg(m_expectedCommands.size())
                        .arg(m_currentDataRate / 26, 0, 'f', 0));
            m_framesSinceLastEmit = 0;
        }

        if (checkLoopBoundary())
        {
            completeCurrentLoop();
            resetLoopState();
        }
    }
}


// ════════════════════════════════════════════════════════════════
// REST OF EXISTING FUNCTIONS (unchanged)
// ════════════════════════════════════════════════════════════════

void RxCompareEngine::setExpectedCommands(const QList<QByteArray> &commands)
{
    m_expectedCommands = commands;
}

void RxCompareEngine::setRepetitionCount(int minRep, int maxRep)
{
    m_minRep = minRep;
    m_maxRep = maxRep;
}

void RxCompareEngine::setComparisonMode(bool strictOrder)
{
    m_strictOrderMode = strictOrder;
}

void RxCompareEngine::setMaxDataLimit(qint64 maxBytes)
{
    m_maxBytesLimit = maxBytes;
}

void RxCompareEngine::setMaxDuration(int seconds)
{
    m_maxDurationSeconds = seconds;
}

void RxCompareEngine::setMaxFrameCount(qint64 maxFrames)
{
    m_maxFramesLimit = maxFrames;
}

void RxCompareEngine::setMaxFileSize(qint64 maxBytes)
{
    m_maxFileSize = maxBytes;
}

void RxCompareEngine::setAutoStopLimits()
{
    setMaxDataLimit(1024LL * 1024LL * 1024LL);
    setMaxDuration(3600);
    setMaxFrameCount(50000000);
    setMaxFileSize(500LL * 1024LL * 1024LL);
}

void RxCompareEngine::enableFileSplitting(qint64 maxBytesPerFile)
{
    m_fileSplittingEnabled = true;
    m_maxBytesPerFile      = maxBytesPerFile;
}



void RxCompareEngine::start()
{
    m_running             = true;
    m_currentLoop         = 0;
    m_totalLoops          = 0;
    m_passedLoops         = 0;
    m_failedLoops         = 0;
    m_totalBytesReceived  = 0;
    m_totalFramesReceived = 0;
    m_lastFrameCount      = 0;
    m_currentDataRate     = 0.0;
    m_peakDataRate        = 0.0;
    m_logFileIndex        = 0;

    resetLoopState();

    m_totalRunTimer.start();
    m_rateTimer.start();
    m_rateUpdateTimer->start(RATE_UPDATE_INTERVAL_MS);

    if (m_maxDurationSeconds > 0)
    {
        if (!m_durationTimer)
        {
            m_durationTimer = new QTimer(this);
            m_durationTimer->setSingleShot(true);
            connect(m_durationTimer, &QTimer::timeout,
                    this, [this]()
            {
                emit limitReached("Duration", m_maxDurationSeconds);
                stop();
            });
        }
        m_durationTimer->start(m_maxDurationSeconds * 1000);
    }

    emit statusUpdate("RxCompare started");
}

void RxCompareEngine::stop()
{
    if (!m_running) return;

    m_rateUpdateTimer->stop();
    if (m_durationTimer) m_durationTimer->stop();

    if (m_totalFramesInLoop > 0 || m_matchedCount > 0)
        completeCurrentLoop();

    m_running = false;

    emit statusUpdate(
                QString("Stopped. Loops: %1, Pass: %2, Fail: %3, Frames: %4")
                .arg(m_totalLoops).arg(m_passedLoops)
                .arg(m_failedLoops).arg(m_totalFramesReceived));
    emit allLoopsCompleted(m_totalLoops, m_passedLoops, m_failedLoops);
}

void RxCompareEngine::updateDataRate()
{
    if (!m_running) return;

    qint64 elapsed = m_rateTimer.elapsed();
    if (elapsed >= 1000)
    {
        qint64 framesThisSecond = m_totalFramesReceived - m_lastFrameCount;
        m_currentDataRate = framesThisSecond * 26.0;
        m_peakDataRate    = qMax(m_peakDataRate, m_currentDataRate);

        qint64 totalSeconds = m_totalRunTimer.elapsed() / 1000;
        if (totalSeconds > 0)
            m_avgDataRate = m_totalBytesReceived /
                    static_cast<double>(totalSeconds);

        m_lastFrameCount = m_totalFramesReceived;
        m_rateTimer.restart();

        emit dataRateUpdate(m_currentDataRate, framesThisSecond);
    }
}


void RxCompareEngine::handleWriterQueueWarning(int size)
{
    qWarning() << "Writer queue warning! Size:" << size;
    emit queueWarning(size);
}

void RxCompareEngine::rotateLogFile()
{
    if (!m_fileSplittingEnabled || !m_loggingEnabled) return;

    m_logFileIndex++;
    emit statusUpdate(
                QString("Log rotated to index %1").arg(m_logFileIndex));
}

void RxCompareEngine::resetLoopState()
{
    m_currentLoop++;
    m_currentExpectedIndex = 0;
    m_currentLoopData.clear();
    m_matchedCount = 0;
    m_missedIndices.clear();
    m_matchedIndicesSet.clear();
    m_totalFramesInLoop = 0;
    m_cmdRepeatCount.clear();
    m_allMatched       = false;
    m_observedRepCount = 0;
    m_framesSinceLastEmit = 0;
    m_seenCommandsInLoop.clear();

    m_loopTimer.start();
    m_lastFrameTimer.start();
}

bool RxCompareEngine::checkLoopBoundary()
{
    if (m_strictOrderMode) return false;

    int maxFrames = m_expectedCommands.size() * m_maxRep * 3;
    if (m_totalFramesInLoop >= maxFrames)
        return true;
    if (!m_allMatched)
        return false;

    if (m_seenCommandsInLoop.size() > m_expectedCommands.size())
        return true;

    if (m_lastFrameTimer.elapsed() >= GAP_TIMEOUT_MS) return true;

    if (m_observedRepCount > 0)
    {
        for (auto it = m_cmdRepeatCount.constBegin();
             it != m_cmdRepeatCount.constEnd(); ++it)
        {
            if (it.value() > m_observedRepCount) return true;
        }
    }

    return false;
}

void RxCompareEngine::completeCurrentLoop()
{
    RxCompareResult result;
    result.loopNumber      = m_currentLoop;
    result.totalCommands   = m_expectedCommands.size();
    result.matchedCommands = m_matchedCount;
    result.receivedFrames  = m_totalFramesInLoop;
    result.elapsedMs       = m_loopTimer.elapsed();
    result.dateTime        = QDateTime::currentDateTime()
            .toString("yyyy-MM-dd HH:mm:ss.zzz");

    if (m_strictOrderMode) {
        result.missedCommandIndices = m_missedIndices;
        result.extraCommands        = 0;

        if (m_currentLoopData.size() > m_expectedCommands.size()) {
            result.extraCommands =
                    m_currentLoopData.size() - m_expectedCommands.size();
            for (int i = m_expectedCommands.size();
                 i < m_currentLoopData.size(); ++i)
                result.extraCommandsList.append(m_currentLoopData.at(i));
        }

        bool correctCount = (m_currentLoopData.size() ==
                             m_expectedCommands.size());
        bool allMatched   = (m_matchedCount == m_expectedCommands.size());
        result.passed     = correctCount && allMatched;

        if (result.passed) {
            result.status = QString("PASS %1/%2")
                    .arg(m_matchedCount).arg(result.totalCommands);
            m_passedLoops++;
        } else {
            if (result.extraCommands > 0)
                result.status = QString("FAIL %1/%2 (Extra:%3)")
                        .arg(m_matchedCount).arg(result.totalCommands)
                        .arg(result.extraCommands);
            else if (m_currentLoopData.size() < m_expectedCommands.size())
                result.status = QString("FAIL %1/%2 (Missing:%3)")
                        .arg(m_matchedCount).arg(result.totalCommands)
                        .arg(m_expectedCommands.size() -
                             m_currentLoopData.size());
            else
                result.status = QString("FAIL %1/%2 (Mismatch:%3)")
                        .arg(m_matchedCount).arg(result.totalCommands)
                        .arg(m_missedIndices.size());
            m_failedLoops++;
        }
    } else {
        m_missedIndices.clear();
        for (int i = 0; i < m_expectedCommands.size(); ++i) {
            if (!m_matchedIndicesSet.contains(i))
                m_missedIndices.append(i);
        }
        result.missedCommandIndices = m_missedIndices;

        QSet<QByteArray> expectedSet(m_expectedCommands.begin(),
                                     m_expectedCommands.end());
        result.extraCommandsList.clear();
        for (const QByteArray &cmd : m_seenCommandsInLoop) {
            if (!expectedSet.contains(cmd))
                result.extraCommandsList.append(cmd);
        }
        result.extraCommands = result.extraCommandsList.size();

        bool allMatched = (m_matchedCount == m_expectedCommands.size());
        bool noMissed   = m_missedIndices.isEmpty();
        bool hasExtras  = (result.extraCommands > 0);
        result.passed   = allMatched && noMissed && !hasExtras;

        if (result.passed) {
            result.status = QString("PASS %1/%2")
                    .arg(m_matchedCount).arg(result.totalCommands);
            m_passedLoops++;
        } else {
            int missedCount = result.totalCommands - m_matchedCount;
            if (hasExtras && missedCount > 0)
                result.status = QString("FAIL %1/%2 (Missed:%3,Extra:%4)")
                        .arg(m_matchedCount).arg(result.totalCommands)
                        .arg(missedCount).arg(result.extraCommands);
            else if (hasExtras)
                result.status = QString("FAIL %1/%2 (Extra:%3)")
                        .arg(m_matchedCount).arg(result.totalCommands)
                        .arg(result.extraCommands);
            else
                result.status = QString("FAIL %1/%2 (Missed:%3)")
                        .arg(m_matchedCount).arg(result.totalCommands)
                        .arg(missedCount);
            m_failedLoops++;
        }
    }

    m_totalLoops++;
    emit loopCompleted(result);
}

bool RxCompareEngine::isValidCommand(const QByteArray &cmd)
{
    if (cmd.size() != 8) return false;

    bool hasNonZero = false;
    for (int i = 0; i < cmd.size(); ++i)
        if (static_cast<quint8>(cmd.at(i)) != 0x00)
        {
            hasNonZero = true; break;
        }
    if (!hasNonZero) return false;

    bool hasNonFF = false;
    for (int i = 0; i < cmd.size(); ++i)
        if (static_cast<quint8>(cmd.at(i)) != 0xFF)
        {
            hasNonFF = true; break;
        }
    if (!hasNonFF) return false;

    return true;
}

