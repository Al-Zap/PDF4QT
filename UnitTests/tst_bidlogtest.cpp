// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "pdfbidlog.h"
#include "pdfbidlogdialog.h"

#include <QtTest>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>

using namespace pdf;

/// Tests of the bid log (PDFBidLog, PDFBidLogDialog)
class BidLogTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    void initTestCase();
    void recordJob();
    void status();
    void entries();
    void orderAndDueSoon();
    void summary();
    void table();
    void json();
    void files();
    void dates_data();
    void dates();
    void mergeChanges();
    void dialogTable();
    void dialogStatus();
    void dialogEdits();
    void dialogYearsAndEnter();
    void dialogWheel();
    void dialogAddRemoveExport();
    void dialogOpenJob();

private:
    static QDate today() { return QDate(2027, 1, 15); }

    /// Log with bids of all states: Alpha (due in 3 days), Bravo (overdue), Charlie (no date),
    /// Delta (sent), Echo (won), Foxtrot (lost), Golf (won 2026), Hotel (not bid)
    static PDFBidLog createLog();

    static PDFBidLogEntry createEntry(const QString& id, const QString& project, PDFBidStatus status, const QDate& dueDate, PDFReal amount);

    static QStringList getProjects(const std::vector<const PDFBidLogEntry*>& entries);
    static QStringList getProjects(const QTableWidget* table);

    /// Answers the next message box by the button
    static void answerMessageBox(QMessageBox::StandardButton button);

    QTemporaryDir m_temporaryDirectory;
};

void BidLogTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
}

PDFBidLogEntry BidLogTest::createEntry(const QString& id, const QString& project, PDFBidStatus status, const QDate& dueDate, PDFReal amount)
{
    PDFBidLogEntry entry;
    entry.id = id;
    entry.project = project;
    entry.status = status;
    entry.dueDate = dueDate;
    entry.amount = amount;
    return entry;
}

PDFBidLog BidLogTest::createLog()
{
    PDFBidLog log;
    log.entries = { createEntry("echo", "Echo", PDFBidStatus::Won, QDate(2027, 1, 5), 40000.0),
                    createEntry("charlie", "Charlie", PDFBidStatus::Estimating, QDate(), 0.0),
                    createEntry("alpha", "Alpha", PDFBidStatus::Estimating, QDate(2027, 1, 18), 12500.0),
                    createEntry("golf", "Golf", PDFBidStatus::Won, QDate(2026, 11, 2), 60000.0),
                    createEntry("delta", "Delta", PDFBidStatus::Sent, QDate(2027, 1, 12), 30000.0),
                    createEntry("bravo", "Bravo", PDFBidStatus::Estimating, QDate(2027, 1, 13), 8000.0),
                    createEntry("foxtrot", "Foxtrot", PDFBidStatus::Lost, QDate(2027, 1, 4), 100000.0),
                    createEntry("hotel", "Hotel", PDFBidStatus::NoBid, QDate(2027, 1, 3), 0.0) };
    log.findEntry("echo")->decidedDate = QDate(2027, 1, 9);
    log.findEntry("echo")->sentDate = QDate(2027, 1, 5);
    log.findEntry("golf")->decidedDate = QDate(2026, 11, 20);
    log.findEntry("delta")->sentDate = QDate(2027, 1, 11);
    log.findEntry("foxtrot")->decidedDate = QDate(2027, 1, 14);
    log.findEntry("hotel")->decidedDate = QDate(2027, 1, 2);
    log.findEntry("alpha")->client = "Acme Builders";
    log.findEntry("alpha")->jobFile = "/jobs/alpha/alpha.pdf4qtset";
    log.findEntry("alpha")->notes = "Addendum 2 pending";
    return log;
}

QStringList BidLogTest::getProjects(const std::vector<const PDFBidLogEntry*>& entries)
{
    QStringList projects;
    for (const PDFBidLogEntry* entry : entries)
    {
        projects << entry->project;
    }
    return projects;
}

QStringList BidLogTest::getProjects(const QTableWidget* table)
{
    QStringList projects;
    for (int row = 0; row < table->rowCount(); ++row)
    {
        projects << table->item(row, pdfviewer::PDFBidLogDialog::ColumnProject)->text();
    }
    return projects;
}

void BidLogTest::answerMessageBox(QMessageBox::StandardButton button)
{
    QTimer::singleShot(0, qApp, [button]()
    {
        QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (messageBox)
        {
            messageBox->button(button)->click();
        }
    });
}

void BidLogTest::recordJob()
{
    PDFBidLog log;
    const QString jobFile = m_temporaryDirectory.filePath("jobs/Millersville.pdf4qtset");

    // A new job is a bid being prepared
    QVERIFY(log.recordJob(jobFile, " Millersville  Site Lighting ", "Acme", QDate(2027, 1, 20), 12500.0, today()));
    QCOMPARE(log.entries.size(), size_t(1));
    const QString id = log.entries[0].id;
    QVERIFY(!id.isEmpty());
    QCOMPARE(log.entries[0].project, QString("Millersville Site Lighting"));
    QCOMPARE(log.entries[0].client, QString("Acme"));
    QCOMPARE(log.entries[0].dueDate, QDate(2027, 1, 20));
    QCOMPARE(log.entries[0].amount, 12500.0);
    QCOMPARE(log.entries[0].status, PDFBidStatus::Estimating);
    QCOMPARE(log.entries[0].updatedDate, today());
    QCOMPARE(QFileInfo(log.entries[0].jobFile), QFileInfo(jobFile));

    // Saved again without a change
    QVERIFY(!log.recordJob(jobFile, "Millersville Site Lighting", "Acme", QDate(2027, 1, 20), 12500.0, today()));

    // The same file written in another way, the bid changed; empty texts and an invalid date erase nothing
    const QString otherPath = m_temporaryDirectory.filePath("jobs/../jobs/MILLERSVILLE.pdf4qtset");
    QVERIFY(log.recordJob(otherPath, QString(), " ", QDate(), 13100.0, today().addDays(1)));
    QCOMPARE(log.entries.size(), size_t(1));
    QCOMPARE(log.entries[0].id, id);
    QCOMPARE(log.entries[0].project, QString("Millersville Site Lighting"));
    QCOMPARE(log.entries[0].client, QString("Acme"));
    QCOMPARE(log.entries[0].dueDate, QDate(2027, 1, 20));
    QCOMPARE(log.entries[0].amount, 13100.0);
    QCOMPARE(log.entries[0].updatedDate, today().addDays(1));
    QCOMPARE(log.findJob(otherPath), &log.entries[0]);
    QVERIFY(!log.findJob(m_temporaryDirectory.filePath("jobs/Other.pdf4qtset")));
    QVERIFY(!log.findJob(QString()));

    // A sent quote still follows the job
    QVERIFY(log.setStatus(id, PDFBidStatus::Sent, today()));
    QVERIFY(log.recordJob(jobFile, "Millersville Lighting", "Acme", QDate(2027, 1, 22), 13500.0, today()));
    QCOMPARE(log.entries[0].amount, 13500.0);
    QCOMPARE(log.entries[0].dueDate, QDate(2027, 1, 22));
    QCOMPARE(log.entries[0].project, QString("Millersville Lighting"));
    QCOMPARE(log.entries[0].status, PDFBidStatus::Sent);

    // An unknown amount (a plan of the job can't be read) keeps the last one
    log.recordJob(jobFile, "Millersville Lighting", "Acme", QDate(2027, 1, 22), qQNaN(), today());
    QCOMPARE(log.entries[0].amount, 13500.0);

    // A decided bid keeps its amount and due date (the estimate is changed for the change orders)
    QVERIFY(log.setStatus(id, PDFBidStatus::Won, today()));
    log.recordJob(jobFile, "Millersville Lighting", "Acme", QDate(2027, 3, 1), 99000.0, today().addDays(30));
    QCOMPARE(log.entries[0].amount, 13500.0);
    QCOMPARE(log.entries[0].dueDate, QDate(2027, 1, 22));
    QCOMPARE(log.entries[0].status, PDFBidStatus::Won);

    // A job without a project is named by its file; no file, no amount
    QVERIFY(log.recordJob(m_temporaryDirectory.filePath("jobs/Walmart 1234.pdf"), QString(), QString(), QDate(), -5.0, today()));
    QCOMPARE(log.entries.size(), size_t(2));
    QCOMPARE(log.entries[1].project, QString("Walmart 1234"));
    QCOMPARE(log.entries[1].amount, 0.0);
    QVERIFY(!log.entries[1].dueDate.isValid());
    QVERIFY(log.entries[1].id != id);
    QVERIFY(!log.recordJob(QString(), "Nothing", QString(), QDate(), 1.0, today()));
    QVERIFY(!log.recordJob("  ", "Nothing", QString(), QDate(), 1.0, today()));
    QCOMPARE(log.entries.size(), size_t(2));
}

void BidLogTest::status()
{
    PDFBidLog log = createLog();

    // Sent sets its date once
    QVERIFY(log.setStatus("alpha", PDFBidStatus::Sent, today()));
    QCOMPARE(log.findEntry("alpha")->sentDate, today());
    QVERIFY(!log.findEntry("alpha")->decidedDate.isValid());
    QVERIFY(!log.setStatus("alpha", PDFBidStatus::Sent, today().addDays(1)));

    // Won and lost set the date of the decision and keep the sent date
    QVERIFY(log.setStatus("alpha", PDFBidStatus::Won, today().addDays(5)));
    QCOMPARE(log.findEntry("alpha")->sentDate, today());
    QCOMPARE(log.findEntry("alpha")->decidedDate, today().addDays(5));
    QVERIFY(!log.findEntry("alpha")->isOpen());
    QVERIFY(log.setStatus("alpha", PDFBidStatus::Lost, today().addDays(6)));
    QCOMPARE(log.findEntry("alpha")->decidedDate, today().addDays(6));

    // Back to the customer: no decision
    QVERIFY(log.setStatus("alpha", PDFBidStatus::Sent, today().addDays(7)));
    QCOMPARE(log.findEntry("alpha")->sentDate, today());
    QVERIFY(!log.findEntry("alpha")->decidedDate.isValid());
    QVERIFY(log.findEntry("alpha")->isOpen());

    // Estimating again
    QVERIFY(log.setStatus("alpha", PDFBidStatus::Estimating, today()));
    QVERIFY(!log.findEntry("alpha")->sentDate.isValid());

    // Won without being marked as sent, not bid
    QVERIFY(log.setStatus("bravo", PDFBidStatus::Won, today()));
    QVERIFY(!log.findEntry("bravo")->sentDate.isValid());
    QCOMPARE(log.findEntry("bravo")->decidedDate, today());
    QVERIFY(log.setStatus("charlie", PDFBidStatus::NoBid, today()));
    QCOMPARE(log.findEntry("charlie")->decidedDate, today());

    QVERIFY(!log.setStatus("unknown", PDFBidStatus::Won, today()));

    for (int i = 0; i < int(PDFBidStatus::LastStatus); ++i)
    {
        const PDFBidStatus bidStatus = PDFBidStatus(i);
        QVERIFY(!PDFBidLog::getStatusName(bidStatus).isEmpty());
        QVERIFY(!PDFBidLog::getStatusKey(bidStatus).isEmpty());
        QCOMPARE(PDFBidLog::getStatusFromKey(PDFBidLog::getStatusKey(bidStatus)), bidStatus);
    }
    QCOMPARE(PDFBidLog::getStatusFromKey("nonsense"), PDFBidStatus::Estimating);
}

void BidLogTest::entries()
{
    PDFBidLog log = createLog();
    const size_t count = log.entries.size();

    // A bid typed by the user gets an id; an id already used is replaced
    PDFBidLogEntry entry;
    entry.project = "India";
    const QString id = log.addEntry(entry);
    QVERIFY(!id.isEmpty());
    QCOMPARE(log.findEntry(id)->project, QString("India"));
    entry.id = "alpha";
    const QString secondId = log.addEntry(entry);
    QVERIFY(secondId != "alpha");
    QVERIFY(secondId != id);
    entry.id = "juliet";
    QCOMPARE(log.addEntry(entry), QString("juliet"));
    QCOMPARE(log.entries.size(), count + 3);

    QVERIFY(log.removeEntry(id));
    QVERIFY(!log.removeEntry(id));
    QVERIFY(!log.findEntry(id));
    QCOMPARE(log.entries.size(), count + 2);
    QCOMPARE(log.findEntry("alpha")->project, QString("Alpha"));

    const PDFBidLog& constLog = log;
    QCOMPARE(constLog.findEntry("alpha"), log.findEntry("alpha"));
    QCOMPARE(constLog.findJob("/jobs/alpha/ALPHA.pdf4qtset"), log.findEntry("alpha"));
}

void BidLogTest::orderAndDueSoon()
{
    const PDFBidLog log = createLog();

    // Open bids by the due date (no date last), then the decided ones, the newest decision first
    QCOMPARE(getProjects(log.getSortedEntries()), QStringList({ "Delta", "Bravo", "Alpha", "Charlie", "Foxtrot", "Echo", "Hotel", "Golf" }));

    // Bids being prepared, which are due within a week or late; a sent quote is not due
    QCOMPARE(getProjects(log.getDueSoon(today())), QStringList({ "Bravo", "Alpha" }));
    QCOMPARE(getProjects(log.getDueSoon(today(), 2)), QStringList({ "Bravo" }));
    QCOMPARE(getProjects(log.getDueSoon(QDate(2027, 1, 1))), QStringList());
    QCOMPARE(getProjects(log.getDueSoon(QDate(2027, 1, 11))), QStringList({ "Bravo", "Alpha" }));
    QCOMPARE(getProjects(log.getDueSoon(QDate(2027, 1, 10))), QStringList({ "Bravo" }));

    QCOMPARE(PDFBidLog::getDueText(*log.findEntry("alpha"), today()), QString("due in 3 days"));
    QCOMPARE(PDFBidLog::getDueText(*log.findEntry("alpha"), QDate(2027, 1, 17)), QString("due tomorrow"));
    QCOMPARE(PDFBidLog::getDueText(*log.findEntry("alpha"), QDate(2027, 1, 18)), QString("due today"));
    QCOMPARE(PDFBidLog::getDueText(*log.findEntry("alpha"), QDate(2027, 1, 19)), QString("1 day overdue"));
    QCOMPARE(PDFBidLog::getDueText(*log.findEntry("bravo"), today()), QString("2 days overdue"));
    QCOMPARE(PDFBidLog::getDueText(*log.findEntry("charlie"), today()), QString());
    QCOMPARE(PDFBidLog::getDueText(*log.findEntry("delta"), today()), QString());
    QCOMPARE(PDFBidLog::getDueText(*log.findEntry("echo"), today()), QString());

    int days = 0;
    QVERIFY(log.findEntry("bravo")->getDaysToDue(today(), days));
    QCOMPARE(days, -2);
    QVERIFY(!log.findEntry("charlie")->getDaysToDue(today(), days));
}

void BidLogTest::summary()
{
    const PDFBidLog log = createLog();

    const PDFBidLogSummary all = log.getSummary();
    QCOMPARE(all.estimatingCount, 3);
    QCOMPARE(all.sentCount, 1);
    QCOMPARE(all.wonCount, 2);
    QCOMPARE(all.lostCount, 1);
    QCOMPARE(all.noBidCount, 1);
    QCOMPARE(all.estimatingAmount, 20500.0);
    QCOMPARE(all.sentAmount, 30000.0);
    QCOMPARE(all.wonAmount, 100000.0);
    QCOMPARE(all.lostAmount, 100000.0);
    QCOMPARE(all.getWinRateByAmount(), 50.0);
    QVERIFY(qAbs(all.getWinRate() - 66.667) < 0.01);

    // By the year of the due date; a bid without any date belongs to no year
    QCOMPARE(log.getYears(), std::vector<int>({ 2027, 2026 }));
    const PDFBidLogSummary year2027 = log.getSummary(2027);
    QCOMPARE(year2027.estimatingCount, 2);
    QCOMPARE(year2027.wonCount, 1);
    QCOMPARE(year2027.wonAmount, 40000.0);
    QCOMPARE(year2027.lostCount, 1);
    QCOMPARE(year2027.getWinRate(), 50.0);
    const PDFBidLogSummary year2026 = log.getSummary(2026);
    QCOMPARE(year2026.wonCount, 1);
    QCOMPARE(year2026.estimatingCount + year2026.sentCount + year2026.lostCount + year2026.noBidCount, 0);
    QCOMPARE(year2026.getWinRate(), 100.0);
    QCOMPARE(log.getSummary(2001), PDFBidLogSummary());
    QCOMPARE(PDFBidLogSummary().getWinRate(), 0.0);
    QCOMPARE(PDFBidLogSummary().getWinRateByAmount(), 0.0);

    QCOMPARE(PDFBidLog::getYear(*log.findEntry("charlie")), 0);
    PDFBidLogEntry entry;
    entry.updatedDate = QDate(2025, 5, 5);
    QCOMPARE(PDFBidLog::getYear(entry), 2025);
    entry.sentDate = QDate(2024, 5, 5);
    QCOMPARE(PDFBidLog::getYear(entry), 2024);

    const QString text = PDFBidLog::getSummaryText(all);
    QVERIFY2(text.contains("Open: 4 ($50,500.00), of that sent: 1 ($30,000.00)."), qPrintable(text));
    QVERIFY2(text.contains("Won 2 of 3 decided bids (67 %), $100,000.00 of $200,000.00 (50 % of the amount)."), qPrintable(text));
    QVERIFY(text.contains("Not bid: 1."));
    QCOMPARE(PDFBidLog::getSummaryText(PDFBidLogSummary()), QString("No open bids."));
}

void BidLogTest::table()
{
    const PDFBidLog log = createLog();
    const std::vector<QStringList> table = log.createTable();
    QCOMPARE(table.size(), size_t(9));
    QCOMPARE(table[0], QStringList({ "Project", "Client", "Due", "Amount", "Status", "Sent", "Decided", "Notes", "Job File" }));
    QCOMPARE(table[1].mid(0, 8), QStringList({ "Delta", "", "2027-01-12", "30000.00", "Sent", "2027-01-11", "", "" }));
    QCOMPARE(table[3].mid(0, 8), QStringList({ "Alpha", "Acme Builders", "2027-01-18", "12500.00", "Estimating", "", "", "Addendum 2 pending" }));
    QVERIFY(table[3][8].endsWith("alpha.pdf4qtset"));
    QCOMPARE(table[5].mid(0, 7), QStringList({ "Foxtrot", "", "2027-01-04", "100000.00", "Lost", "", "2027-01-14" }));
    QCOMPARE(table[7][4], QString("No Bid"));
    QCOMPARE(PDFBidLog().createTable().size(), size_t(1));
}

void BidLogTest::json()
{
    const PDFBidLog log = createLog();

    bool ok = false;
    QCOMPARE(PDFBidLog::fromJson(log.toJson(), &ok), log);
    QVERIFY(ok);
    QCOMPARE(PDFBidLog::fromJson(PDFBidLog().toJson(), &ok), PDFBidLog());
    QVERIFY(ok);

    // Entries without an id or with a repeated id get a new one, entries without any text are dropped, wrong values corrected
    const QByteArray data = R"({ "bids": [
        { "id": "a", "project": "A", "amount": -5, "status": "won", "dueDate": "2027-02-30" },
        { "project": "No id" },
        { "id": "a", "project": "Repeated" },
        "text",
        { "id": "c", "amount": 100 },
        { "id": "b", "project": "B", "amount": 1500.5, "status": "unknown", "dueDate": "2027-02-03" } ] })";
    const PDFBidLog readLog = PDFBidLog::fromJson(data, &ok);
    QVERIFY(ok);
    QCOMPARE(readLog.entries.size(), size_t(4));
    QCOMPARE(readLog.entries[0].id, QString("a"));
    QCOMPARE(readLog.entries[0].project, QString("A"));
    QCOMPARE(readLog.entries[0].amount, 0.0);
    QCOMPARE(readLog.entries[0].status, PDFBidStatus::Won);
    QVERIFY(!readLog.entries[0].dueDate.isValid());
    QCOMPARE(readLog.entries[1].project, QString("No id"));
    QVERIFY(!readLog.entries[1].id.isEmpty());
    QCOMPARE(readLog.entries[2].project, QString("Repeated"));
    QVERIFY(readLog.entries[2].id != "a");
    QVERIFY(readLog.entries[2].id != readLog.entries[1].id);
    QCOMPARE(readLog.entries[3].id, QString("b"));
    QCOMPARE(readLog.entries[3].amount, 1500.5);
    QCOMPARE(readLog.entries[3].status, PDFBidStatus::Estimating);
    QCOMPARE(readLog.entries[3].dueDate, QDate(2027, 2, 3));

    // An object without bids is an empty log
    QVERIFY(PDFBidLog::fromJson("{ \"bids\": 5 }", &ok).entries.empty());
    QVERIFY(ok);

    // Not a bid log
    for (const QByteArray& wrongData : { QByteArray("garbage"), QByteArray("[1, 2]"), QByteArray() })
    {
        ok = true;
        QVERIFY(PDFBidLog::fromJson(wrongData, &ok).entries.empty());
        QVERIFY2(!ok, wrongData.constData());
    }
}

void BidLogTest::files()
{
    const QString fileName = m_temporaryDirectory.filePath("log/bid-log.json");
    const PDFBidLog log = createLog();

    // A missing file is an empty log
    bool ok = false;
    QVERIFY(PDFBidLog::load(fileName, &ok).entries.empty());
    QVERIFY(ok);

    // The directory is created
    QVERIFY(PDFBidLog::save(log, fileName));
    QCOMPARE(PDFBidLog::load(fileName, &ok), log);
    QVERIFY(ok);

    // The environment variable names the file of the user
    qputenv("PDF4QT_BID_LOG", fileName.toUtf8());
    QCOMPARE(PDFBidLog::getDefaultFileName(), fileName);
    QCOMPARE(PDFBidLog::load(), log);
    PDFBidLog changedLog = log;
    changedLog.removeEntry("hotel");
    QVERIFY(PDFBidLog::save(changedLog));
    QCOMPARE(PDFBidLog::load(fileName), changedLog);
    qunsetenv("PDF4QT_BID_LOG");
    QVERIFY(PDFBidLog::getDefaultFileName().endsWith("bid-log.json"));
    QVERIFY(PDFBidLog::getDefaultFileName() != fileName);

    // A damaged file is reported, and it is kept when the log is saved over it
    QFile file(fileName);
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    file.write("{ damaged");
    file.close();
    ok = true;
    QVERIFY(PDFBidLog::load(fileName, &ok).entries.empty());
    QVERIFY(!ok);
    QVERIFY(PDFBidLog::save(log, fileName));
    QCOMPARE(PDFBidLog::load(fileName, &ok), log);
    QVERIFY(ok);
    QFile damagedFile(fileName + ".damaged");
    QVERIFY(damagedFile.open(QFile::ReadOnly));
    QCOMPARE(damagedFile.readAll(), QByteArray("{ damaged"));

    // A second damaged file does not replace the first one
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    file.write("[ damaged again");
    file.close();
    QVERIFY(PDFBidLog::save(log, fileName));
    QFile secondDamagedFile(fileName + ".damaged2");
    QVERIFY(secondDamagedFile.open(QFile::ReadOnly));
    QCOMPARE(secondDamagedFile.readAll(), QByteArray("[ damaged again"));
    damagedFile.seek(0);
    QCOMPARE(damagedFile.readAll(), QByteArray("{ damaged"));
}

void BidLogTest::dates_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("isPast");
    QTest::addColumn<QDate>("date");

    // The day of the test is 1/15/2027
    QTest::newRow("empty") << "  " << false << QDate();
    QTest::newRow("us") << "2/3/2027" << false << QDate(2027, 2, 3);
    QTest::newRow("iso") << "2027-02-03" << false << QDate(2027, 2, 3);
    QTest::newRow("time") << "1/22/2027 2:00 PM" << false << QDate(2027, 1, 22);
    QTest::newRow("time-24") << "1/22/27, 14:00" << false << QDate(2027, 1, 22);
    QTest::newRow("invitation") << "Friday, January 22nd, 2027 at 2:00 p.m. EST" << false << QDate(2027, 1, 22);
    QTest::newRow("short-month") << "Thurs. Feb. 4, 2027 @ 2pm" << false << QDate(2027, 2, 4);
    QTest::newRow("no-comma") << "Sept 9 2027 by noon" << false << QDate(2027, 9, 9);
    QTest::newRow("no-year") << "2/3" << false << QDate(2027, 2, 3);
    QTest::newRow("no-year-time") << "Wed Feb 3 at 10 AM" << false << QDate(2027, 2, 3);
    QTest::newRow("last-december") << "12/28" << false << QDate(2026, 12, 28);
    QTest::newRow("next-august") << "8/1" << false << QDate(2027, 8, 1);
    QTest::newRow("sent-august") << "8/1" << true << QDate(2026, 8, 1);
    QTest::newRow("sent-december") << "12/28" << true << QDate(2026, 12, 28);
    QTest::newRow("sent-today") << "1/15" << true << QDate(2027, 1, 15);
    QTest::newRow("no-leap-day") << "2/29" << false << QDate();
    QTest::newRow("wrong-day") << "2/30/2027" << false << QDate();
    QTest::newRow("text") << "2 weeks after the addendum" << false << QDate();
    QTest::newRow("tbd") << "TBD" << false << QDate();
}

void BidLogTest::dates()
{
    QFETCH(QString, text);
    QFETCH(bool, isPast);
    QFETCH(QDate, date);
    QCOMPARE(PDFBidLog::parseDate(text, today(), isPast), date);
    if (text == "2/29")
    {
        QCOMPARE(PDFBidLog::parseDate(text, QDate(2028, 1, 15)), QDate(2028, 2, 29));
    }
}

void BidLogTest::mergeChanges()
{
    const PDFBidLog base = createLog();
    QCOMPARE(PDFBidLog::merge(base, base, base), base);

    // The dialog: a status, a removed bid and a new bid
    PDFBidLog own = base;
    QVERIFY(own.setStatus("alpha", PDFBidStatus::Sent, today()));
    QVERIFY(own.removeEntry("hotel"));
    own.addEntry(createEntry("india", "India", PDFBidStatus::Estimating, QDate(), 1000.0));

    // Meanwhile another window saved the job of Alpha with a new bid and a new job
    PDFBidLog other = base;
    QVERIFY(other.recordJob("/jobs/alpha/alpha.pdf4qtset", "Alpha", "Acme Builders", QDate(2027, 1, 18), 13000.0, today()));
    QVERIFY(other.recordJob("/jobs/juliet/juliet.pdf4qtset", "Juliet", "Turner", QDate(2027, 1, 25), 5000.0, today()));

    const PDFBidLog merged = PDFBidLog::merge(base, own, other);
    QCOMPARE(merged.entries.size(), base.entries.size() + 1);
    QCOMPARE(merged.findEntry("alpha")->status, PDFBidStatus::Sent);
    QCOMPARE(merged.findEntry("alpha")->sentDate, today());
    QCOMPARE(merged.findEntry("alpha")->amount, 13000.0);
    QVERIFY(!merged.findEntry("hotel"));
    QVERIFY(merged.findEntry("india"));
    QVERIFY(merged.findJob("/jobs/juliet/juliet.pdf4qtset"));

    // A bid removed by the other window stays removed, unless it was changed here
    other.removeEntry("bravo");
    other.removeEntry("alpha");
    const PDFBidLog removed = PDFBidLog::merge(base, own, other);
    QVERIFY(!removed.findEntry("bravo"));
    QVERIFY(removed.findEntry("alpha"));
}

void BidLogTest::dialogTable()
{
    const PDFBidLog log = createLog();
    pdfviewer::PDFBidLogDialog dialog(log, nullptr, today());
    using Dialog = pdfviewer::PDFBidLogDialog;

    QTableWidget* table = dialog.findChild<QTableWidget*>("bidLogTable");
    QComboBox* filterComboBox = dialog.findChild<QComboBox*>("filterComboBox");
    QComboBox* yearComboBox = dialog.findChild<QComboBox*>("yearComboBox");
    QLabel* summaryLabel = dialog.findChild<QLabel*>("summaryLabel");
    QVERIFY(table && filterComboBox && yearComboBox && summaryLabel);

    // Open bids by their due date
    QCOMPARE(dialog.getFilter(), Dialog::Filter::Open);
    QCOMPARE(getProjects(table), QStringList({ "Delta", "Bravo", "Alpha", "Charlie" }));
    QCOMPARE(dialog.getEntryId(2), QString("alpha"));
    QCOMPARE(dialog.getEntryId(99), QString());
    QCOMPARE(table->item(2, Dialog::ColumnClient)->text(), QString("Acme Builders"));
    QVERIFY(table->item(2, Dialog::ColumnDue)->text().contains("due in 3 days"));
    QVERIFY(table->item(2, Dialog::ColumnDue)->text().contains("1/18/27"));
    QCOMPARE(table->item(2, Dialog::ColumnAmount)->text(), QString("$12,500.00"));
    QCOMPARE(table->item(3, Dialog::ColumnAmount)->text(), QString());
    QCOMPARE(table->item(2, Dialog::ColumnNotes)->text(), QString("Addendum 2 pending"));
    QCOMPARE(table->item(0, Dialog::ColumnSent)->text(), QString("1/11/27"));
    QVERIFY(table->item(2, Dialog::ColumnProject)->toolTip().contains("alpha.pdf4qtset"));

    // An overdue bid is red and bold, a bid due soon bold, a sent quote plain
    QCOMPARE(table->item(1, Dialog::ColumnDue)->foreground().color(), QColor(192, 0, 0));
    QVERIFY(table->item(1, Dialog::ColumnDue)->font().bold());
    QVERIFY(table->item(2, Dialog::ColumnDue)->font().bold());
    QVERIFY(table->item(2, Dialog::ColumnDue)->foreground().color() != QColor(192, 0, 0));
    QVERIFY(!table->item(0, Dialog::ColumnDue)->font().bold());
    QCOMPARE(table->item(0, Dialog::ColumnDue)->text(), QString("1/12/27"));

    // Status of each row
    QComboBox* statusComboBox = qobject_cast<QComboBox*>(table->cellWidget(0, Dialog::ColumnStatus));
    QVERIFY(statusComboBox);
    QCOMPARE(statusComboBox->count(), int(PDFBidStatus::LastStatus));
    QCOMPARE(statusComboBox->currentText(), QString("Sent"));
    QCOMPARE(qobject_cast<QComboBox*>(table->cellWidget(1, Dialog::ColumnStatus))->currentText(), QString("Estimating"));

    // Summary with the bids due soon
    QVERIFY(summaryLabel->text().contains("Open: 4 ($50,500.00)"));
    QVERIFY(summaryLabel->text().contains("Won 2 of 3 decided bids"));
    QVERIFY(summaryLabel->text().contains("Due soon: Bravo (2 days overdue), Alpha (due in 3 days)"));

    // Filters
    dialog.setFilter(Dialog::Filter::All);
    QCOMPARE(getProjects(table), QStringList({ "Delta", "Bravo", "Alpha", "Charlie", "Foxtrot", "Echo", "Hotel", "Golf" }));
    dialog.setFilter(Dialog::Filter::Won);
    QCOMPARE(getProjects(table), QStringList({ "Echo", "Golf" }));
    QCOMPARE(table->item(0, Dialog::ColumnDecided)->text(), QString("1/9/27"));
    dialog.setFilter(Dialog::Filter::Lost);
    QCOMPARE(getProjects(table), QStringList({ "Foxtrot" }));

    // Years
    QCOMPARE(yearComboBox->count(), 3);
    QCOMPARE(yearComboBox->itemText(1), QString("2027"));
    QCOMPARE(yearComboBox->itemText(2), QString("2026"));
    dialog.setFilter(Dialog::Filter::All);
    yearComboBox->setCurrentIndex(2);
    QCOMPARE(getProjects(table), QStringList({ "Golf" }));
    QVERIFY(summaryLabel->text().contains("No open bids."));
    QVERIFY(summaryLabel->text().contains("Won 1 of 1 decided bids (100 %)"));
    yearComboBox->setCurrentIndex(1);
    QCOMPARE(table->rowCount(), 6);

    QVERIFY(!dialog.isModified());
    QCOMPARE(dialog.getLog(), log);

    // A log with decided bids only shows all of them; an empty log explains itself
    PDFBidLog decidedLog;
    decidedLog.entries = { createEntry("echo", "Echo", PDFBidStatus::Won, QDate(2027, 1, 5), 40000.0) };
    pdfviewer::PDFBidLogDialog decidedDialog(decidedLog, nullptr, today());
    QCOMPARE(decidedDialog.getFilter(), Dialog::Filter::All);
    QCOMPARE(decidedDialog.findChild<QTableWidget*>("bidLogTable")->rowCount(), 1);

    pdfviewer::PDFBidLogDialog emptyDialog(PDFBidLog(), nullptr, today());
    QCOMPARE(emptyDialog.getFilter(), Dialog::Filter::Open);
    QVERIFY(emptyDialog.findChild<QLabel*>("summaryLabel")->text().contains("The log is empty"));
    QVERIFY(!emptyDialog.findChild<QPushButton*>("removeButton")->isEnabled());
    QVERIFY(!emptyDialog.findChild<QPushButton*>("openJobButton")->isEnabled());
    QVERIFY(!emptyDialog.findChild<QPushButton*>("exportButton")->isEnabled());
    QVERIFY(emptyDialog.findChild<QPushButton*>("addButton")->isEnabled());
}

void BidLogTest::dialogStatus()
{
    pdfviewer::PDFBidLogDialog dialog(createLog(), nullptr, today());
    using Dialog = pdfviewer::PDFBidLogDialog;
    QTableWidget* table = dialog.findChild<QTableWidget*>("bidLogTable");

    // The quote of Alpha is sent: it stays among the open bids without the days left
    QComboBox* statusComboBox = qobject_cast<QComboBox*>(table->cellWidget(2, Dialog::ColumnStatus));
    statusComboBox->setCurrentIndex(int(PDFBidStatus::Sent));
    Q_EMIT statusComboBox->activated(int(PDFBidStatus::Sent));
    QCoreApplication::processEvents();
    QVERIFY(dialog.isModified());
    QCOMPARE(dialog.getLog().findEntry("alpha")->status, PDFBidStatus::Sent);
    QCOMPARE(dialog.getLog().findEntry("alpha")->sentDate, today());
    QCOMPARE(getProjects(table), QStringList({ "Delta", "Bravo", "Alpha", "Charlie" }));
    QCOMPARE(table->item(2, Dialog::ColumnSent)->text(), QString("1/15/27"));
    QCOMPARE(table->item(2, Dialog::ColumnDue)->text(), QString("1/18/27"));
    QCOMPARE(dialog.getEntryId(table->currentRow()), QString("delta"));

    // Delta is won: it leaves the open bids
    statusComboBox = qobject_cast<QComboBox*>(table->cellWidget(0, Dialog::ColumnStatus));
    statusComboBox->setCurrentIndex(int(PDFBidStatus::Won));
    Q_EMIT statusComboBox->activated(int(PDFBidStatus::Won));
    QCoreApplication::processEvents();
    QCOMPARE(dialog.getLog().findEntry("delta")->status, PDFBidStatus::Won);
    QCOMPARE(dialog.getLog().findEntry("delta")->decidedDate, today());
    QCOMPARE(getProjects(table), QStringList({ "Bravo", "Alpha", "Charlie" }));
    QVERIFY(dialog.findChild<QLabel*>("summaryLabel")->text().contains("Won 3 of 4 decided bids (75 %)"));

    dialog.setFilter(Dialog::Filter::Won);
    QCOMPARE(getProjects(table), QStringList({ "Delta", "Echo", "Golf" }));
}

void BidLogTest::dialogEdits()
{
    pdfviewer::PDFBidLogDialog dialog(createLog(), nullptr, today());
    using Dialog = pdfviewer::PDFBidLogDialog;
    QTableWidget* table = dialog.findChild<QTableWidget*>("bidLogTable");

    auto type = [&](const QString& project, int column, const QString& text)
    {
        for (int row = 0; row < table->rowCount(); ++row)
        {
            if (table->item(row, Dialog::ColumnProject)->text() == project)
            {
                table->item(row, column)->setText(text);
                QCoreApplication::processEvents();
                return;
            }
        }
        QFAIL(qPrintable(QString("No row of %1").arg(project)));
    };
    auto cell = [&](const QString& project, int column) -> QString
    {
        for (int row = 0; row < table->rowCount(); ++row)
        {
            if (table->item(row, Dialog::ColumnProject)->text() == project)
            {
                return table->item(row, column)->text();
            }
        }
        return QString("?");
    };

    // Due date of the bid without one: it moves before the later bids
    type("Charlie", Dialog::ColumnDue, "1/16/2027");
    QVERIFY(dialog.isModified());
    QCOMPARE(dialog.getLog().findEntry("charlie")->dueDate, QDate(2027, 1, 16));
    QCOMPARE(getProjects(table), QStringList({ "Delta", "Bravo", "Charlie", "Alpha" }));
    QCOMPARE(cell("Charlie", Dialog::ColumnDue), QString("1/16/27 (due tomorrow)"));

    // Other ways of writing a date; the text with the days left can be typed over
    type("Charlie", Dialog::ColumnDue, "2027-01-17");
    QCOMPARE(dialog.getLog().findEntry("charlie")->dueDate, QDate(2027, 1, 17));
    type("Charlie", Dialog::ColumnDue, "1/19/27 (due in 2 days)");
    QCOMPARE(dialog.getLog().findEntry("charlie")->dueDate, QDate(2027, 1, 19));
    type("Charlie", Dialog::ColumnDue, "2/3");
    QCOMPARE(dialog.getLog().findEntry("charlie")->dueDate, QDate(2027, 2, 3));
    type("Charlie", Dialog::ColumnDue, "Feb 10");
    QCOMPARE(dialog.getLog().findEntry("charlie")->dueDate, QDate(2027, 2, 10));

    // A wrong date is refused, an empty one removes the date
    type("Charlie", Dialog::ColumnDue, "someday");
    QCOMPARE(dialog.getLog().findEntry("charlie")->dueDate, QDate(2027, 2, 10));
    QVERIFY(cell("Charlie", Dialog::ColumnDue).startsWith("2/10/27"));
    type("Charlie", Dialog::ColumnDue, "");
    QVERIFY(!dialog.getLog().findEntry("charlie")->dueDate.isValid());

    // Amount
    type("Charlie", Dialog::ColumnAmount, "$18,250.50");
    QCOMPARE(dialog.getLog().findEntry("charlie")->amount, 18250.5);
    QCOMPARE(cell("Charlie", Dialog::ColumnAmount), QString("$18,250.50"));
    type("Charlie", Dialog::ColumnAmount, "a lot");
    QCOMPARE(dialog.getLog().findEntry("charlie")->amount, 18250.5);
    type("Charlie", Dialog::ColumnAmount, "-4");
    QCOMPARE(dialog.getLog().findEntry("charlie")->amount, 18250.5);
    type("Charlie", Dialog::ColumnAmount, "20000");
    QCOMPARE(cell("Charlie", Dialog::ColumnAmount), QString("$20,000.00"));
    QVERIFY(dialog.findChild<QLabel*>("summaryLabel")->text().contains("Open: 4 ($70,500.00)"));

    // Texts; a bid keeps its name
    type("Charlie", Dialog::ColumnClient, " Turner ");
    QCOMPARE(dialog.getLog().findEntry("charlie")->client, QString("Turner"));
    type("Charlie", Dialog::ColumnNotes, "Walkthrough Tuesday");
    QCOMPARE(dialog.getLog().findEntry("charlie")->notes, QString("Walkthrough Tuesday"));
    type("Charlie", Dialog::ColumnProject, "  ");
    QCOMPARE(dialog.getLog().findEntry("charlie")->project, QString("Charlie"));
    QCOMPARE(getProjects(table), QStringList({ "Delta", "Bravo", "Alpha", "Charlie" }));
    type("Charlie", Dialog::ColumnProject, "Charlie Plaza");
    QCOMPARE(dialog.getLog().findEntry("charlie")->project, QString("Charlie Plaza"));

    // Dates of the sent quote and of the decision
    type("Delta", Dialog::ColumnSent, "1/10/2027");
    QCOMPARE(dialog.getLog().findEntry("delta")->sentDate, QDate(2027, 1, 10));
    dialog.setFilter(Dialog::Filter::Lost);
    type("Foxtrot", Dialog::ColumnDecided, "1/13/2027");
    QCOMPARE(dialog.getLog().findEntry("foxtrot")->decidedDate, QDate(2027, 1, 13));

    // The same text typed again is no change
    pdfviewer::PDFBidLogDialog unchangedDialog(createLog(), nullptr, today());
    QTableWidget* unchangedTable = unchangedDialog.findChild<QTableWidget*>("bidLogTable");
    unchangedTable->item(2, Dialog::ColumnClient)->setText("Acme Builders");
    unchangedTable->item(2, Dialog::ColumnAmount)->setText("$12,500.00");
    QCoreApplication::processEvents();
    QVERIFY(!unchangedDialog.isModified());
    QCOMPARE(unchangedDialog.getLog(), createLog());
}

void BidLogTest::dialogYearsAndEnter()
{
    pdfviewer::PDFBidLogDialog dialog(createLog(), nullptr, today());
    using Dialog = pdfviewer::PDFBidLogDialog;
    QTableWidget* table = dialog.findChild<QTableWidget*>("bidLogTable");
    QComboBox* yearComboBox = dialog.findChild<QComboBox*>("yearComboBox");
    QCOMPARE(yearComboBox->count(), 3);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));

    // Enter finishes the typing; it does not press Add Bid. The new year is in the list.
    const size_t bidCount = dialog.getLog().entries.size();
    const int row = int(getProjects(table).indexOf("Alpha"));
    table->setCurrentCell(row, Dialog::ColumnDue);
    table->editItem(table->item(row, Dialog::ColumnDue));
    QLineEdit* editor = table->viewport()->findChild<QLineEdit*>();
    QVERIFY(editor);
    editor->setText("1/18/2028");
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(dialog.getLog().findEntry("alpha")->dueDate, QDate(2028, 1, 18));
    QCoreApplication::processEvents();
    QCOMPARE(dialog.getLog().entries.size(), bidCount);
    QVERIFY(dialog.isVisible());
    QCOMPARE(yearComboBox->count(), 4);
    QCOMPARE(yearComboBox->itemText(1), QString("2028"));
    QCOMPARE(yearComboBox->currentIndex(), 0);

    // The selected year stays selected; its last bid moved to another year shows all bids
    yearComboBox->setCurrentIndex(1);
    QCOMPARE(getProjects(table), QStringList({ "Alpha" }));
    table->item(0, Dialog::ColumnDue)->setText("1/18/2027");
    QCoreApplication::processEvents();
    QCOMPARE(yearComboBox->count(), 3);
    QCOMPARE(yearComboBox->currentIndex(), 0);
    QCOMPARE(table->rowCount(), 4);
}

void BidLogTest::dialogAddRemoveExport()
{
    pdfviewer::PDFBidLogDialog dialog(createLog(), nullptr, today());
    using Dialog = pdfviewer::PDFBidLogDialog;
    QTableWidget* table = dialog.findChild<QTableWidget*>("bidLogTable");
    dialog.setFilter(Dialog::Filter::Won);
    dialog.findChild<QComboBox*>("yearComboBox")->setCurrentIndex(2);

    // A new bid is shown among the open bids of all years
    dialog.addBid();
    QVERIFY(dialog.isModified());
    QCOMPARE(dialog.getLog().entries.size(), size_t(9));
    QCOMPARE(dialog.getFilter(), Dialog::Filter::Open);
    QCOMPARE(dialog.findChild<QComboBox*>("yearComboBox")->currentIndex(), 0);
    QCOMPARE(getProjects(table), QStringList({ "Delta", "Bravo", "Alpha", "Charlie", "New bid" }));
    QCOMPARE(table->currentRow(), 4);
    const QString id = dialog.getEntryId(4);
    QVERIFY(!id.isEmpty());
    QVERIFY(dialog.getLog().findEntry(id)->jobFile.isEmpty());
    QVERIFY(!dialog.findChild<QPushButton*>("openJobButton")->isEnabled());
    QVERIFY(dialog.findChild<QPushButton*>("removeButton")->isEnabled());

    // Remove asks first
    answerMessageBox(QMessageBox::No);
    dialog.removeSelectedBid();
    QCOMPARE(dialog.getLog().entries.size(), size_t(9));
    answerMessageBox(QMessageBox::Yes);
    dialog.removeSelectedBid();
    QCOMPARE(dialog.getLog().entries.size(), size_t(8));
    QVERIFY(!dialog.getLog().findEntry(id));
    QCOMPARE(getProjects(table), QStringList({ "Delta", "Bravo", "Alpha", "Charlie" }));

    // CSV of all bids, whatever is shown
    const QString fileName = m_temporaryDirectory.filePath("bid-log.csv");
    QString errorMessage;
    QVERIFY2(dialog.exportCsv(fileName, &errorMessage), qPrintable(errorMessage));
    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const QByteArray csv = file.readAll();
    QVERIFY(csv.startsWith("\xEF\xBB\xBFProject,Client,Due,Amount,Status,Sent,Decided,Notes,Job File\r\n"));
    QVERIFY(csv.contains("Alpha,Acme Builders,2027-01-18,12500.00,Estimating,,,Addendum 2 pending,"));
    QVERIFY(csv.contains("Golf,,2026-11-02,60000.00,Won,,2026-11-20,,"));
    QCOMPARE(csv.count("\r\n"), 9);

    QVERIFY(!dialog.exportCsv(m_temporaryDirectory.filePath("missing/bid-log.csv"), &errorMessage));
    QVERIFY(errorMessage.contains("bid-log.csv"));
}

void BidLogTest::dialogOpenJob()
{
    PDFBidLog log = createLog();
    const QString jobFile = m_temporaryDirectory.filePath("alpha.pdf4qtset");
    {
        QFile file(jobFile);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("{}");
    }
    log.findEntry("alpha")->jobFile = jobFile;
    log.findEntry("bravo")->jobFile = m_temporaryDirectory.filePath("removed.pdf4qtset");
    using Dialog = pdfviewer::PDFBidLogDialog;

    {
        // The job of the selected bid
        pdfviewer::PDFBidLogDialog dialog(log, nullptr, today());
        QTableWidget* table = dialog.findChild<QTableWidget*>("bidLogTable");
        QPushButton* openJobButton = dialog.findChild<QPushButton*>("openJobButton");
        QCOMPARE(dialog.getEntryId(table->currentRow()), QString("delta"));
        QVERIFY(!openJobButton->isEnabled());      // a bid typed by hand

        table->setCurrentCell(2, Dialog::ColumnProject);
        QVERIFY(openJobButton->isEnabled());
        QTest::mouseClick(openJobButton, Qt::LeftButton);
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.getJobFileToOpen(), jobFile);
        QVERIFY(!dialog.isModified());
    }

    {
        // A job, which was moved or deleted
        pdfviewer::PDFBidLogDialog dialog(log, nullptr, today());
        QTableWidget* table = dialog.findChild<QTableWidget*>("bidLogTable");
        table->setCurrentCell(1, Dialog::ColumnProject);
        answerMessageBox(QMessageBox::Ok);
        QTest::mouseClick(dialog.findChild<QPushButton*>("openJobButton"), Qt::LeftButton);
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
        QVERIFY(dialog.getJobFileToOpen().isEmpty());
    }
}

void BidLogTest::dialogWheel()
{
    // Scrolling of the log over the status of a bid must not change it
    pdfviewer::PDFBidLogDialog dialog(createLog(), nullptr, today());
    using Dialog = pdfviewer::PDFBidLogDialog;
    QTableWidget* table = dialog.findChild<QTableWidget*>("bidLogTable");
    dialog.show();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    table->setFocus();

    QComboBox* statusComboBox = qobject_cast<QComboBox*>(table->cellWidget(1, Dialog::ColumnStatus));
    QVERIFY(statusComboBox);
    const int index = statusComboBox->currentIndex();
    auto wheel = [statusComboBox](int delta)
    {
        const QPointF position = statusComboBox->rect().center();
        QWheelEvent event(position, statusComboBox->mapToGlobal(position), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(statusComboBox, &event);
    };
    wheel(-120);
    wheel(120);
    wheel(120);
    QCoreApplication::processEvents();
    QCOMPARE(qobject_cast<QComboBox*>(table->cellWidget(1, Dialog::ColumnStatus)), statusComboBox);
    QCOMPARE(statusComboBox->currentIndex(), index);
    QVERIFY(!dialog.isModified());
}

QTEST_MAIN(BidLogTest)

#include "tst_bidlogtest.moc"
