#ifndef DATACOMPARE_H
#define DATACOMPARE_H

#include <QObject>
#include <QByteArray>
#include <QList>
#include <QString>
#include <QMap>
#include <QSet>
#include <QThread>
#include <QVector>
#include <QApplication>

struct CompareResult {
    int totalLoops;
    int completeLoops;          // All commands matched
    int partialLoops;           // Some commands matched
    QMap<int, QList<int>> missedCommandsPerLoop;  // Loop# -> List of missed command indices (0-based)
    QMap<int, int> matchedCountPerLoop;            // Loop# -> matched count
    QMap<int, int> totalCommandsPerLoop;           // Loop# -> total expected
    QMap<int, int> receivedCountPerLoop;           // Loop# -> total received in this loop
    QString summary;
    double matchPercentage;
    qint64 processingTimeMs;
};

class DataCompare : public QObject
{
    Q_OBJECT
public:
    explicit DataCompare(QObject *parent = nullptr);

    // Load files
    bool loadExpectedCommands(const QString &filePath, QString &error);
    bool loadReceivedData(const QString &filePath, QString &error);

    // Compare
    void startCompare();
    void stopCompare();
    bool isRunning() const { return m_running; }

    // Results
    CompareResult getResult() const { return m_result; }
    QList<QByteArray> expectedCommands() const { return m_expectedCommands; }
    QList<QByteArray> receivedFrames() const { return m_receivedFrames; }

    // Save log
    bool saveCompareLog(const QString &filePath, QString &error);

    // Settings
    void setMinRepetition(int min) { m_minRep = min; }
    void setMaxRepetition(int max) { m_maxRep = max; }
    void setExpectedCommandCount(int count) { m_expectedCmdCount = count; }
    int expectedCommandCount() const { return m_expectedCmdCount; }

signals:
    void progressUpdate(int current, int total, const QString &status);
    void compareComplete(const CompareResult &result);
    void errorOccurred(const QString &error);
    void loopFound(int loopNum, int matched, int total, int received);

private:
    QByteArray parseHexLine(const QString &line);
    QByteArray extractCommand(const QByteArray &frame26);
    void processComparison();
    void compareLoop(int loopNum, const QList<QByteArray> &receivedCmds);

    QList<QByteArray> m_expectedCommands;   // Expected: N commands (8-byte)
    QList<QByteArray> m_receivedFrames;     // Received: M frames (26-byte)
    CompareResult m_result;

    int m_minRep;
    int m_maxRep;
    int m_expectedCmdCount;
    bool m_running;

    static const quint8 START_BYTE_1 = 0x0D;
    static const quint8 START_BYTE_2 = 0x0A;
    static const quint8 END_BYTE = 0xAB;
};

#endif // DATACOMPARE_H
