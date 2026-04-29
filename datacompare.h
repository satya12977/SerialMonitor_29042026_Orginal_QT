#ifndef DATACOMPARE_H
#define DATACOMPARE_H

#include <QObject>
#include <QByteArray>
#include <QList>
#include <QString>
#include <QMap>
#include <QSet>
#include <QVector>
#include <QApplication>

// Match source enumeration
enum MatchSource {
    NO_MATCH    = 0,
    MATCH_FILE1 = 1,
    MATCH_FILE2 = 2,
    MATCH_BOTH  = 3
};

// ─────────────────────────────────────────────────────────────────────────────
// Per-loop result
// ─────────────────────────────────────────────────────────────────────────────
struct LoopResult {
    int loopNumber;           // 1-based loop index
    int totalExpected;        // Total expected commands in this loop

    // Per-command match source (index = expected command index)
    QMap<int, MatchSource> commandMatchSource;

    // Counts
    int matchedBoth;          // Found in BOTH File1 and File2
    int matchedFile1Only;     // Found ONLY in File1
    int matchedFile2Only;     // Found ONLY in File2
    int missedBoth;           // Missed in BOTH files → FAIL

    // Extra commands (not in expected list)
    QList<QByteArray> extraInFile1;
    QList<QByteArray> extraInFile2;

    // Overall for this loop
    bool isPerfect;           // true = all expected found in at least one file
    double matchPercent;      // (matched / total) * 100
};

// ─────────────────────────────────────────────────────────────────────────────
// Overall compare result
// ─────────────────────────────────────────────────────────────────────────────
struct CompareResult {
    int totalLoops;
    int completeLoops;        // All expected found (at least one file each)
    int partialLoops;         // At least one command missed in both files

    QList<LoopResult> loopResults;

    // Aggregate counts
    int totalExpected;
    int totalMatchedBoth;
    int totalMatchedFile1Only;
    int totalMatchedFile2Only;
    int totalMissedBoth;

    double matchPercentage;
    qint64 processingTimeMs;

    bool isDualFileMode;
    int  loopsInFile1;
    int  loopsInFile2;

    QString summary;
};

// ─────────────────────────────────────────────────────────────────────────────
// DataCompare class
// ─────────────────────────────────────────────────────────────────────────────
class DataCompare : public QObject
{
    Q_OBJECT

public:
    explicit DataCompare(QObject *parent = nullptr);

    // ── File loading ─────────────────────────────────────────────────────────
    bool loadExpectedCommands(const QString &filePath, QString &error);
    bool loadReceivedData    (const QString &filePath, QString &error); // single / legacy
    bool loadReceivedData1   (const QString &filePath, QString &error); // dual file 1
    bool loadReceivedData2   (const QString &filePath, QString &error); // dual file 2

    // ── Compare control ───────────────────────────────────────────────────────
    void startCompare();
    void startSingleFileCompare();
    void startDualFileCompare();
    void stopCompare();
    bool isRunning() const { return m_running; }

    // ── Results ───────────────────────────────────────────────────────────────
    CompareResult           getResult()          const { return m_result; }
    QVector<QByteArray>     expectedCommands()   const { return m_expectedCommands; }
    QVector<QByteArray>     receivedFrames()     const { return m_receivedFrames; }
    QVector<QByteArray>     receivedFrames1()    const { return m_receivedFrames1; }
    QVector<QByteArray>     receivedFrames2()    const { return m_receivedFrames2; }

    //const QVector<QByteArray>& getExpectedCommands() const { return m_expectedCommands; }

    // ── Save log ──────────────────────────────────────────────────────────────
    bool saveCompareLog(const QString &filePath, QString &error);

    // ── Settings ──────────────────────────────────────────────────────────────
    void setMinRepetition      (int min)   { m_minRep         = min;   }
    void setMaxRepetition      (int max)   { m_maxRep         = max;   }
    void setExpectedCommandCount(int count){ m_expectedCmdCount = count; }
    int  expectedCommandCount  () const    { return m_expectedCmdCount; }
    void clearReceivedData2() { m_receivedFrames2.clear(); }

signals:
    void progressUpdate  (int current, int total, const QString &status);
    void compareComplete (const CompareResult &result);
    void errorOccurred   (const QString &error);

    // loopNumber(1-based), matchedBoth, file1Only, file2Only,
    // missedBoth, totalExpected
    void loopFound(int loopNumber,
                   int matchedBoth,
                   int file1Only,
                   int file2Only,
                   int missedBoth,
                   int totalExpected);

private:
    // ── Frame / byte constants ────────────────────────────────────────────────
    static constexpr quint8 START_BYTE_1 = 0x0D;
    static constexpr quint8 START_BYTE_2 = 0x0A;
    static constexpr quint8 END_BYTE     = 0xAB;

    static constexpr int FRAME_SIZE      = 26;
    static constexpr int CMD_OFFSET      = 16;
    static constexpr int CMD_SIZE        =  8;

    // ── Helper methods ────────────────────────────────────────────────────────
    QByteArray parseHexLine  (const QString  &line)         const;
    QByteArray extractCommand(const QByteArray &frame26)    const;
    bool       isZeroCommand (const QByteArray &cmd)        const;
    bool       isValidFrame  (const QByteArray &frame)      const;

    // Load helper
    bool loadReceivedDataHelper(const QString      &filePath,
                                QVector<QByteArray> &frames,
                                const QString       &fileLabel,
                                QString             &error);

    // Extract unique (no zeros, no consecutive duplicates within a loop)
    // commands from raw frames, split into loops defined by expected[0]..expected[last]
    QVector<QList<QByteArray>>
    extractLoopsFromFrames(const QVector<QByteArray> &frames,
                           const QString             &fileLabel) const;

    // Core comparison for one loop
    LoopResult compareOneLoop(int                      loopNumber,
                              const QList<QByteArray> &cmdsFile1,
                              const QList<QByteArray> &cmdsFile2) const;

    // Processing
    void processSingleFileComparison();
    void processDualFileComparison();

    // Summary text
    void buildSummary(int loops1Count, int loops2Count);

    // ── Data storage ──────────────────────────────────────────────────────────
    QVector<QByteArray> m_expectedCommands;

    QVector<QByteArray> m_receivedFrames;   // single-file mode
    QVector<QByteArray> m_receivedFrames1;  // dual-file mode – file 1
    QVector<QByteArray> m_receivedFrames2;  // dual-file mode – file 2

    CompareResult m_result;

    int  m_minRep;
    int  m_maxRep;
    int  m_expectedCmdCount;
    bool m_running;
};

#endif // DATACOMPARE_H
