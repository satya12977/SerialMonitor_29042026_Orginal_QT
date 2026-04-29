// simulator.h
#ifndef SIMULATOR_H
#define SIMULATOR_H

#include <QObject>
#include <QTimer>
#include <QList>
#include <QByteArray>
#include <QElapsedTimer>

class Simulator : public QObject
{
    Q_OBJECT
public:
    struct SimCommand {
        QByteArray fullFrame26Bytes;
        QByteArray payload8Bytes;
        int repeatCount;
        QString label;
    };

    explicit Simulator(QObject *parent = Q_NULLPTR);
    ~Simulator();

    // Command management
    void addCommandFromPayload(const QByteArray &payload8, int repeatCount = 8,
                               const QString &label = QString());
    void addCommandFromFullFrame(const QByteArray &frame26, int repeatCount = 8,
                                 const QString &label = QString());
    void setCommands(const QList<SimCommand> &commands);
    void clearCommands();
    int commandCount() const;
    QList<SimCommand> commands() const;

    // Generate
    void generateCommands(int count, int repeatCount = 8);
    QByteArray generateUniquePayload(int index);

    // Settings
    void setInterval(int milliseconds);
    int interval() const;
    bool isRunning() const;
    void setLooping(bool loop);
    bool isLooping() const;
    void setMaxLoops(int loops);    // ADD THIS LINE
    int maxLoops() const;           // ADD THIS LINE
    void setRepeatCount(int count);
    int repeatCount() const;

    // Target timing per loop
    void setTargetLoopDurationMs(int ms);
    int targetLoopDurationMs() const;
    double lastLoopDuration() const;

    // Payload position
    void setPayloadPosition(int startByte);
    int payloadPosition() const;

    // Frame utilities
    static QByteArray createFrameWithPayload(const QByteArray &payload, int position);
    static bool parseHexString(const QString &hexStr, QByteArray &outBytes, QString &error);
    static bool validateFrame(const QByteArray &frame);

    // File operations
    bool loadFromFile(const QString &filePath, QString &error);
    bool saveToFile(const QString &filePath, QString &error) const;
    bool save26ByteFile(const QString &filePath, QString &error) const;
    bool save8ByteFile(const QString &filePath, QString &error) const;

    // Statistics
    quint64 framesSent() const;
    quint64 loopCount() const;
    int currentCommandIndex() const;
    int currentRepeatIndex() const;

    // Constants
    static const quint8 START_BYTE_1 = 0x0D;
    static const quint8 START_BYTE_2 = 0x0A;
    static const quint8 END_BYTE     = 0xAB;
    static const int FRAME_SIZE      = 26;
    static const int HEADER_SIZE     = 2;
    static const int DEFAULT_INTERVAL_MS    = 2;
    static const int DEFAULT_REPEAT_COUNT   = 8;
    static const int DEFAULT_TARGET_LOOP_MS = 5625;

signals:
    void frameGenerated(const QByteArray &frame);
    void simulationStarted();
    void simulationStopped();
    void commandChanged(int cmdIndex, int totalCmds, const QString &label);
    void progressUpdate(int currentCmd, int totalCmds,
                        int currentRepeat, int totalRepeats);
    void loopCompleted(int loopNum, double loopDurationSec);
    void errorOccurred(const QString &error);
    void commandsGenerated(int count);
    void timingReport(int loopNum, double actualSec,
                      double targetSec, int frameCount);

public slots:
    void start();
    void stop();

private slots:
    void onBurstTick();

private:
    int  calculateFramesPerLoop() const;
    void startNewLoop();
    void recalculateBurst();

    QTimer        *m_timer;
    QElapsedTimer  m_loopElapsed;
    QElapsedTimer  m_totalElapsed;

    QList<SimCommand> m_commands;
    int      m_currentCmdIndex;
    int      m_currentRepeatCount;
    int      m_interval;
    int      m_defaultRepeatCount;
    bool     m_looping;          // true = keep looping, false = single pass
     int      m_maxLoops;
     quint64  m_framesSent;
     // ADD THIS LINE - maximum loops (0 = infinite)    quint64  m_framesSent;
    quint64  m_loopCount;
    int      m_payloadPosition;

    // Timing engine
    int      m_targetLoopMs;
    int      m_framesPerLoop;
    quint64  m_framesThisLoop;
    int      m_timerIntervalMs;
    int      m_burstSize;
    double   m_lastLoopDuration;
    int      m_correctionCounter;
};

#endif // SIMULATOR_H
