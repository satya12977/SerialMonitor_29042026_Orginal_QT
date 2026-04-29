#ifndef RXCOMPAREENGINE_H
#define RXCOMPAREENGINE_H

#include <QObject>
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QQueue>
#include <QFile>
#include <QTimer>
#include <QElapsedTimer>
#include <QSet>
#include <QMap>
#include <QList>
#include <QByteArray>
#include <QString>
#include <QFileInfo>
#include <QDir>
#include <QDateTime>
#include <QTextStream>
#include <QAtomicInt>

// ════════════════════════════════════════════════════════════════
// RX COMPARE RESULT STRUCTURE
// ════════════════════════════════════════════════════════════════
struct RxCompareResult
{
    int         loopNumber       = 0;
    int         totalCommands    = 0;
    int         matchedCommands  = 0;
    int         receivedFrames   = 0;
    int         extraCommands    = 0;
    qint64      elapsedMs        = 0;
    bool        passed           = false;
    QString     status;
    QString     dateTime;
    QList<int>        missedCommandIndices;
    QList<QByteArray> extraCommandsList;
};



// ════════════════════════════════════════════════════════════════
// RX COMPARE ENGINE
// ════════════════════════════════════════════════════════════════
class RxCompareEngine : public QObject
{
    Q_OBJECT

public:
    static const int RATE_UPDATE_INTERVAL_MS = 1000;
    static const int GAP_TIMEOUT_MS          = 500;
    static const int SIGNAL_EMIT_INTERVAL    = 100;

    explicit RxCompareEngine(QObject *parent = nullptr);
    ~RxCompareEngine();

    // Configuration
    void setExpectedCommands(const QList<QByteArray> &commands);
    void setRepetitionCount(int minRep, int maxRep);
    void setComparisonMode(bool strictOrder);
    void setMaxDataLimit(qint64 maxBytes);
    void setMaxDuration(int seconds);
    void setMaxFrameCount(qint64 maxFrames);
    void setMaxFileSize(qint64 maxBytes);
    void setAutoStopLimits();

    // Frame logging
    void enableFileSplitting(qint64 maxBytesPerFile);
    qint64 framesLogged() const;

    // Control
    void start();
    void stop();
    void feedFrame(const QByteArray &frame26);




signals:
    void loopCompleted(const RxCompareResult &result);
    void frameProcessed(const QByteArray &frame26,
                        const QByteArray &extracted8,
                        int cmdIndex,
                        bool isMatch,
                        bool isSkipped);
    void allLoopsCompleted(int total, int passed, int failed);
    void dataRateUpdate(double bytesPerSec, qint64 framesPerSec);
    void statusUpdate(const QString &status);
    void limitReached(const QString &limitType, qint64 value);
    void queueWarning(int size);

private slots:
    void updateDataRate();

private:
    void resetLoopState();
    bool checkLoopBoundary();
    void completeCurrentLoop();
    bool isValidCommand(const QByteArray &cmd);
    void handleWriterQueueWarning(int size);
    void rotateLogFile();

    // Expected commands
    QList<QByteArray> m_expectedCommands;
    int m_minRep;
    int m_maxRep;

    // State
    bool m_running;
    bool m_strictOrderMode;
    int  m_currentLoop;
    int  m_matchedCount;
    int  m_totalFramesInLoop;
    bool m_allMatched;
    int  m_observedRepCount;
    int  m_currentExpectedIndex;

    // Loop data
    QList<QByteArray>  m_currentLoopData;
    QList<int>         m_missedIndices;
    QSet<int>          m_matchedIndicesSet;
    QMap<int,int>      m_cmdRepeatCount;
    QSet<QByteArray>   m_seenCommandsInLoop;

    // Statistics
    int    m_totalLoops;
    int    m_passedLoops;
    int    m_failedLoops;
    qint64 m_totalBytesReceived;
    qint64 m_totalFramesReceived;
    qint64 m_lastFrameCount;
    double m_currentDataRate;
    double m_peakDataRate;
    double m_avgDataRate;
    int    m_framesSinceLastEmit;

    // Timers
    QElapsedTimer m_totalRunTimer;
    QElapsedTimer m_loopTimer;
    QElapsedTimer m_lastFrameTimer;
    QElapsedTimer m_rateTimer;
    QTimer       *m_rateUpdateTimer;
    QTimer       *m_durationTimer;

    // Limits
    qint64 m_maxBytesLimit;
    qint64 m_maxFramesLimit;
    qint64 m_maxFileSize;
    int    m_maxDurationSeconds;

    // File logging
    bool               m_loggingEnabled;
    QString            m_baseLogPath;
    int                m_logFileIndex;
    qint64             m_currentFileSize;
    qint64             m_maxBytesPerFile;
    bool               m_fileSplittingEnabled;
};

#endif // RXCOMPAREENGINE_H
