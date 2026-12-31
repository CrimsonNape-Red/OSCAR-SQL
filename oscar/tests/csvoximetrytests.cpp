/* CSV oximetry Unit Tests
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include <memory>

#include <QTimeZone>

#include "csvoximetrytests.h"
#include "SleepLib/loader_plugins/csvoximetry.h"
#include "SleepLib/machine.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/session.h"

#define TESTDATA_PATH "./testdata/"

using namespace CsvOximetry;

static QDateTime local(int y, int mo, int d, int h, int mi, int s)
{
    return QDateTime(QDate(y, mo, d), QTime(h, mi, s));
}

void CsvOximetryTests::initTestCase()
{
    p_profile = new Profile(TESTDATA_PATH "profile/", false);
    schema::init();
}

void CsvOximetryTests::cleanupTestCase()
{
    delete p_profile;
    p_profile = nullptr;
}

void CsvOximetryTests::testPlainRows()
{
    // The example shown in the wizard: no header needed, any sampling rate.
    const Result r = parse(QStringLiteral(
        "2026-11-02 02:24:12,97,58\n"
        "2026-11-02 02:24:16,96,59\n"
        "2026-11-02 02:24:17,95,61\n"));
    QVERIFY(r.ok());
    QCOMPARE(r.rows, 3);
    QCOMPARE(r.recordings.size(), 1);
    const Recording &rec = r.recordings.first();
    QCOMPARE(rec.samples.size(), 3);
    QCOMPARE(rec.start(), local(2026, 11, 2, 2, 24, 12));
    QCOMPARE(rec.end(), local(2026, 11, 2, 2, 24, 17));
    QCOMPARE(rec.samples[1].spo2, 96);
    QCOMPARE(rec.samples[1].pulse, 59);
}

void CsvOximetryTests::testHeaderInAnyOrder()
{
    const Result r = parse(QStringLiteral(
        "﻿Pulse Rate (bpm);Oxygen Level (%);Timestamp\r\n"
        "58;97;2026-11-02T02:24:12\r\n"
        "59;96;2026-11-02T02:24:16\r\n"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(r.recordings.first().samples[0].spo2, 97);
    QCOMPARE(r.recordings.first().samples[0].pulse, 58);
    QCOMPARE(r.recordings.first().start(), local(2026, 11, 2, 2, 24, 12));
}

void CsvOximetryTests::testSeparateDateAndTimeColumns()
{
    const Result r = parse(QStringLiteral(
        "Date,Time,SpO2,PR\n"
        "\"2026-11-02\",\"02:24\",97,58\n"
        "2026-11-02,02:25,96,59\n"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(r.recordings.first().samples.size(), 2);
    QCOMPARE(r.recordings.first().end(), local(2026, 11, 2, 2, 25, 0));
}

void CsvOximetryTests::testMissingAndOutOfRange()
{
    const Result r = parse(QStringLiteral(
        "2026-11-02 02:24:12,97,58\n"
        "2026-11-02 02:24:13,,\n"
        "2026-11-02 02:24:14,0,0\n"
        "2026-11-02 02:24:15,--,255\n"
        "2026-11-02 02:24:16,127,61\n"
        "2026-11-02 02:24:17,96.6,60\n"));
    QVERIFY(r.ok());
    const auto &s = r.recordings.first().samples;
    QCOMPARE(s.size(), 6);
    for (int i : { 1, 2, 3 }) {
        QCOMPARE(s[i].spo2, 0);
    }
    QCOMPARE(s[3].pulse, 0);
    QCOMPARE(s[4].spo2, 0);      // out of range
    QCOMPARE(s[4].pulse, 61);
    QCOMPARE(s[5].spo2, 97);     // rounded
    QCOMPARE(r.badRows, 0);      // a missing reading is not a bad row
}

void CsvOximetryTests::testUnsortedAndRepeated()
{
    const Result r = parse(QStringLiteral(
        "2026-11-02 02:24:20,95,60\n"
        "2026-11-02 02:24:12,97,58\n"
        "2026-11-02 02:24:16,90,50\n"
        "2026-11-02 02:24:16,96,59\n"));
    QVERIFY(r.ok());
    const auto &s = r.recordings.first().samples;
    QCOMPARE(s.size(), 3);
    QCOMPARE(s[0].spo2, 97);
    QCOMPARE(s[1].spo2, 96);     // the last row for a repeated time wins
    QCOMPARE(s[2].spo2, 95);
}

void CsvOximetryTests::testGapsSplitRecordings()
{
    const Result r = parse(QStringLiteral(
        "2026-11-01 23:00:00,97,58\n"
        "2026-11-01 23:04:59,96,59\n"     // 4:59 later: same recording
        "2026-11-02 23:00:00,95,60\n"     // the next night
        "2026-11-02 23:00:04,95,60\n"
        "2026-11-03 10:00:00,,\n"));      // alone and without readings: dropped
    QVERIFY(r.ok());
    QCOMPARE(r.recordings.size(), 2);
    QCOMPARE(r.recordings[0].samples.size(), 2);
    QCOMPARE(r.recordings[1].start(), local(2026, 11, 2, 23, 0, 0));

    const Result tight = parse(QStringLiteral(
        "2026-11-01 23:00:00,97,58\n"
        "2026-11-01 23:00:10,96,59\n"), 5);
    QCOMPARE(tight.recordings.size(), 2);
}

void CsvOximetryTests::testOffsetAndVariants()
{
    // With an offset, converted to local time.
    const Result r = parse(QStringLiteral(
        "2026-07-15T00:59:45+02:00,97,58\n"
        "2026-07-14 22:59:46Z,96,59\n"
        "2026-07-14T17:59:47-0500,96,59\n"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(r.recordings.size(), 1);
    const auto &s = r.recordings.first().samples;
    QCOMPARE(s.size(), 3);
    const QDateTime utc(QDate(2026, 7, 14), QTime(22, 59, 45), QTimeZone::utc());
    QCOMPARE(s[0].time, utc.toLocalTime());
    QCOMPARE(s[1].time, utc.addSecs(1).toLocalTime());
    QCOMPARE(s[2].time, utc.addSecs(2).toLocalTime());

    // Milliseconds, and minutes without seconds.
    const Result m = parse(QStringLiteral(
        "2026-07-14 22:59:00,96,59\n"
        "2026-07-14 22:59:47.25,96,59\n"
        "2026-07-14 23:00,96,59\n"));
    QVERIFY(m.ok());
    QCOMPARE(m.recordings.size(), 1);
    QCOMPARE(m.recordings.first().samples.size(), 3);
    QCOMPARE(m.recordings.first().samples[1].time, local(2026, 7, 14, 22, 59, 47).addMSecs(250));
    QCOMPARE(m.recordings.first().end(), local(2026, 7, 14, 23, 0, 0));
}

void CsvOximetryTests::testO2InsightProExport()
{
    // As Wellue's O2 Insight Pro exports it: quoted 12-hour times with a comma inside,
    // a trailing comma, 255 / 65535 for no reading.
    const Result r = parse(QStringLiteral(
        "Time,SpO2(%),Pulse Rate(bpm),Motion,SpO2 Reminder,PR Reminder,\r\n"
        "\"10:59:17PM Jul 15, 2026\",97,84,0,0,0,\r\n"
        "\"10:59:21PM Jul 15, 2026\",96,85,0,0,0,\r\n"
        "\"12:00:01AM Jul 16, 2026\",95,80,3,0,0,\r\n"
        "\"08:20:01AM Jul 16, 2026\",255,65535,14,0,0,\r\n"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(r.badRows, 0);
    QCOMPARE(r.recordings.size(), 2);   // split at the long pause; the last row, alone and empty, is dropped
    const auto &first = r.recordings[0].samples;
    QCOMPARE(first[0].time, local(2026, 7, 15, 22, 59, 17));
    QCOMPARE(first[0].spo2, 97);
    QCOMPARE(first[0].pulse, 84);       // not Motion or a reminder
    QCOMPARE(r.recordings[1].start(), local(2026, 7, 16, 0, 0, 1));   // 12 AM is midnight
}

void CsvOximetryTests::testBadLinesReported()
{
    const Result r = parse(QStringLiteral(
        "DateTime,SpO2,Pulse\n"
        "2026-11-02 02:24:12,97,58\n"
        "02/11/2026 02:24:13,97,58\n"
        "2026-11-02 02:24:14,96,59\n"
        "2026-11-02 02:24:15,96,59\n"));
    QVERIFY(r.ok());
    QCOMPARE(r.rows, 4);
    QCOMPARE(r.badRows, 1);
    QCOMPARE(r.problems.size(), 1);
    QVERIFY(r.problems.first().startsWith(QStringLiteral("line 3:")));
    QCOMPARE(r.recordings.first().samples.size(), 3);
}

// A spreadsheet's date (month/day/year, no seconds) is not read, and which way round its day and
// month are can't be told: the message names the first such date, its line and the form wanted.
void CsvOximetryTests::testUnreadDateIsNamed()
{
    const Result r = parse(QStringLiteral(
        "DateTime,SpO2,Pulse\r\n"
        "12/11/2026 0:34,96,71\r\n"
        "12/11/2026 0:34,96,72\r\n"));
    QVERIFY(!r.ok());
    QCOMPARE(r.badRows, 2);
    QVERIFY2(r.error.contains(QStringLiteral("line 2")), qPrintable(r.error));
    QVERIFY2(r.error.contains(QStringLiteral("\"12/11/2026 0:34\"")), qPrintable(r.error));
    QVERIFY2(r.error.contains(QStringLiteral("2026-11-02 02:24:16")), qPrintable(r.error));
}

// The header can name the form of the dates in place of the column's name, which says which
// number is the month: the same rows are 11 December or 12 November.
void CsvOximetryTests::testHeaderNamesDateOrder()
{
    const QString rows = QStringLiteral(
        "12/11/2026 0:34:16,96,71\r\n"
        "12/11/2026 0:34:17,96,72\r\n"
        "12/11/2026 12:00:00 PM,95,70\r\n");
    const Result us = parse(QStringLiteral("mm/dd/yyyy hh:mm:ss,SpO2,Pulse\r\n") + rows);
    QVERIFY2(us.ok(), qPrintable(us.error));
    QCOMPARE(us.badRows, 0);
    QCOMPARE(us.recordings.first().start(), local(2026, 12, 11, 0, 34, 16));
    QCOMPARE(us.recordings.last().end(), local(2026, 12, 11, 12, 0, 0));
    QCOMPARE(us.recordings.first().samples.first().pulse, 71);

    const Result eu = parse(QStringLiteral("SpO2;Pulse;DD/MM/YYYY HH:MM:SS\n96;71;12/11/2026 0:34:16\n96;72;12/11/2026 0:34:17\n"));
    QVERIFY2(eu.ok(), qPrintable(eu.error));
    QCOMPARE(eu.recordings.first().start(), local(2026, 11, 12, 0, 34, 16));
    QCOMPARE(eu.recordings.first().samples.first().spo2, 96);

    // two columns; dots; a two-digit year; 12 AM is midnight
    const Result two = parse(QStringLiteral(
        "dd.mm.yy,hh:mm:ss,SpO2,Pulse\n"
        "11.12.26,12:34:16 AM,96,71\n"
        "11.12.26,12:34:17 AM,96,72\n"));
    QVERIFY2(two.ok(), qPrintable(two.error));
    QCOMPARE(two.recordings.first().start(), local(2026, 12, 11, 0, 34, 16));

    // the usual form is still read under such a header, and a date that can't be is reported
    const Result mixed = parse(QStringLiteral(
        "dd/mm/yyyy hh:mm:ss,SpO2,Pulse\n"
        "2026-11-12 00:34:16,96,71\n"
        "12/11/2026 0:34:17,96,72\n"
        "12/13/2026 0:34:18,96,72\n"));
    QVERIFY(mixed.ok());
    QCOMPARE(mixed.badRows, 1);      // no month 13
    QCOMPARE(mixed.recordings.first().samples.size(), 2);
    QCOMPARE(mixed.recordings.first().end(), local(2026, 11, 12, 0, 34, 17));

    // without the form in the header, such dates are refused, and the message says how to name it
    const Result plain = parse(QStringLiteral("DateTime,SpO2,Pulse\r\n") + rows);
    QVERIFY(!plain.ok());
    QVERIFY2(plain.error.contains(QStringLiteral("mm/dd/yyyy hh:mm:ss")), qPrintable(plain.error));
}

// Formats typed in the wizard: what they read, and that they write an example they read back.
void CsvOximetryTests::testUserDateFormat()
{
    const QDateTime when = local(2026, 11, 23, 14, 5, 16);
    const struct { const char *format; const char *text; } cases[] = {
        { "mm/dd/yyyy hh:mm:ss",       "11/23/2026 14:05:16" },
        { "MM/dd/yyyy HH:mm:ss",       "11/23/2026 14:05:16" },
        { "dd/mm/yyyy hh:mm:ss",       "23/11/2026 14:05:16" },
        { "d.m.yy h:mm:ss",            "23.11.26 14:05:16" },
        { "mm/dd/yyyy hh:mm:ss AP",    "11/23/2026 02:05:16 PM" },
        { "m/d/yyyy h:mm:ss AM/PM",    "11/23/2026 2:05:16 PM" },
        { "hh:mm:ss dd/mm/yyyy",       "14:05:16 23/11/2026" },
        { "yyyymmddhhmmss",            "20261123140516" },
        { "yyyy-mm-ddThh:mm:ss",       "2026-11-23T14:05:16" },
        { "ddd, mmm d, yyyy hh:mm:ss", "Mon, Nov 23, 2026 14:05:16" },
        { "d mmmm yyyy 'at' hh:mm:ss", "23 November 2026 at 14:05:16" },
    };
    for (const auto &c : cases) {
        const DateFormat f(QString::fromLatin1(c.format));
        QVERIFY2(f.error().isEmpty(), qPrintable(f.pattern() + ": " + f.error()));
        QCOMPARE(f.write(when), QString::fromLatin1(c.text));
        QVERIFY2(f.read(QString::fromLatin1(c.text)) == when, c.format);
    }

    const DateFormat us(QStringLiteral("mm/dd/yyyy hh:mm:ss"));
    QCOMPARE(us.read(QStringLiteral("2/3/2026  4:05:06")), local(2026, 2, 3, 4, 5, 6));    // no leading zeros
    QCOMPARE(us.read(QStringLiteral("2/3/2026 4:05")), local(2026, 2, 3, 4, 5, 0));        // no seconds
    QCOMPARE(us.read(QStringLiteral("2/3/2026 12:05:06 AM")), local(2026, 2, 3, 0, 5, 6)); // AM/PM not in the format
    QVERIFY(!us.read(QStringLiteral("23/11/2026 14:05:16")).isValid());                    // no month 23
    QVERIFY(!us.read(QStringLiteral("11-23-2026 14:05:16")).isValid());
    QVERIFY(!us.read(QStringLiteral("11/23/2026 14:05:16 PM")).isValid());
    const DateFormat ms(QStringLiteral("dd/mm/yyyy hh:mm:ss.zzz"));
    QCOMPARE(ms.read(QStringLiteral("23/11/2026 14:05:16.25")), when.addMSecs(250));
    QCOMPARE(ms.read(QStringLiteral("23/11/2026 14:05:16")), when);
}

void CsvOximetryTests::testUserDateFormatErrors()
{
    QVERIFY(DateFormat(QString()).isEmpty());
    QVERIFY(DateFormat(QString()).error().isEmpty());
    for (const char *bad : { "dd/mm/yyyy", "hh:mm:ss", "dd/mm hh:mm", "dd/mm/yyyy hh", "dd/dd/yyyy hh:mm",
                             "dd/mm/yyy hh:mm", "dd/mm/yyyy hh:mm:sss", "foo", "dd/mm/yyyy 'at hh:mm" }) {
        QVERIFY2(!DateFormat(QString::fromLatin1(bad)).error().isEmpty(), bad);
    }
    QVERIFY(!parse(QStringLiteral("2026-11-02 02:24:12,97,58\n"), 300, QStringLiteral("dd/mm/yyyy")).ok());
}

void CsvOximetryTests::testUserDateFormatInFile()
{
    const QString eu = QStringLiteral("dd/mm/yyyy hh:mm:ss");
    const QString rows = QStringLiteral("12/11/2026 0:34:16,96,71\n12/11/2026 0:34:17,96,72\n");
    // with a header, without one, and with one that names another order: the user's format decides
    for (const QString &head : { QStringLiteral("DateTime,SpO2,Pulse\n"), QString(),
                                 QStringLiteral("mm/dd/yyyy hh:mm:ss,SpO2,Pulse\n") }) {
        const Result r = parse(head + rows, 300, eu);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.rows, 2);
        QCOMPARE(r.badRows, 0);
        QCOMPARE(r.recordings.first().start(), local(2026, 11, 12, 0, 34, 16));
    }
    const Result two = parse(QStringLiteral("Date,Time,SpO2,Pulse\n12/11/2026,0:34:16,96,71\n"), 300, eu);
    QVERIFY2(two.ok(), qPrintable(two.error));
    QCOMPARE(two.recordings.first().start(), local(2026, 11, 12, 0, 34, 16));
    // a remembered format doesn't get in the way of a file in the usual form
    QVERIFY(parse(QStringLiteral("DateTime,SpO2,Pulse\n2026-11-02 02:24:12,97,58\n"), 300, eu).ok());
    // dates that don't fit are refused, naming the format
    const Result wrong = parse(QStringLiteral("DateTime,SpO2,Pulse\n11/23/2026 0:34:16,96,71\n"), 300, eu);
    QVERIFY(!wrong.ok());
    QVERIFY2(wrong.error.contains(eu), qPrintable(wrong.error));
}

// One reading a second whose times lost their seconds: every row of a minute has the same time, so
// all but one is left out. That is said, where it is most of the file; a stray repeat is not.
void CsvOximetryTests::testTimesWithoutSecondsReported()
{
    QString text = QStringLiteral("DateTime,SpO2,Pulse\n");
    for (int minute = 34; minute < 37; minute++) {
        for (int i = 0; i < 60; i++) text += QStringLiteral("2026-12-11 00:%1,96,%2\n").arg(minute).arg(60 + i % 10);
    }
    const Result r = parse(text);
    QVERIFY(r.ok());
    QCOMPARE(r.recordings.first().samples.size(), 3);
    QCOMPARE(r.repeatedRows, 177);
    QCOMPARE(r.badRows, 0);
    QCOMPARE(r.listedBadRows, 0);
    QCOMPARE(r.problems.size(), 1);
    QVERIFY2(r.problems.first().startsWith(QStringLiteral("177 of 180 rows")), qPrintable(r.problems.first()));

    const Result stray = parse(QStringLiteral(
        "2026-11-02 02:24:12,97,58\n"
        "2026-11-02 02:24:16,90,50\n"
        "2026-11-02 02:24:16,96,59\n"
        "2026-11-02 02:24:20,95,60\n"));
    QCOMPARE(stray.repeatedRows, 1);
    QVERIFY(stray.problems.isEmpty());
}

void CsvOximetryTests::testUnusableFiles()
{
    QVERIFY(!parse(QString()).ok());
    QVERIFY(!parse(QStringLiteral("DateTime,SpO2,Pulse\n")).ok());
    QVERIFY(!parse(QStringLiteral("Time,Value\n2026-11-02 02:24:12,97\n")).ok());   // no SpO2/pulse columns
    // Mostly the wrong date format: refused rather than half imported.
    const Result mostly = parse(QStringLiteral(
        "11/02/2026 02:24:12,97,58\n"
        "11/02/2026 02:24:13,97,58\n"
        "2026-11-02 02:24:14,96,59\n"));
    QVERIFY(!mostly.ok());
    // which one; and without a header its first row is not taken for one
    QVERIFY2(mostly.error.contains(QStringLiteral("line 1 has \"11/02/2026 02:24:12\"")), qPrintable(mostly.error));
    QVERIFY(!parse(QStringLiteral("2026-11-02 02:24:12,,\n2026-11-02 02:24:13,0,0\n")).ok());   // no readings
}

void CsvOximetryTests::testContecDetails()
{
    // The .txt Contec's software saves beside each .csv: recognized, so it can be left out quietly.
    const Result details = parse(QStringLiteral(
        "name=\r\nsex=0\r\nage=0\r\nNationality=\r\nweight=0.00 kg\r\nheight=0.00 cm\r\ncomment=\r\n"
        "PIType=0\r\nstartTime=2018-12-04 23:10:55\r\nlength=815\r\n"));
    QVERIFY(details.contecDetails);
    QVERIFY(!details.ok());
    QVERIFY(details.recordings.isEmpty());

    // Its .csv is read, and other unusable text is still reported.
    const Result csv = parse(QStringLiteral(
        "DATE,TIME,SPO2,PULSE,PI\r\n"
        "2018-12-04, 23:10:55, 95, 62, 530\r\n"
        "2018-12-04, 23:10:56, 95, 63, 510\r\n"));
    QVERIFY(!csv.contecDetails);
    QVERIFY2(csv.ok(), qPrintable(csv.error));
    QCOMPARE(csv.recordings.size(), 1);
    QCOMPARE(csv.recordings.first().start(), QDateTime(QDate(2018, 12, 4), QTime(23, 10, 55)));
    QCOMPARE(csv.recordings.first().samples[1].pulse, 63);
    const Result other = parse(QStringLiteral("name=somebody\nlength=3\n"));
    QVERIFY(!other.contecDetails);
    QVERIFY(!other.ok());
}

// "hh:mm:ss dd/mm/yyyy", chosen in the wizard or named by the header; a day (or month, or hour)
// below 10 can have one digit or two.
void CsvOximetryTests::testTimeBeforeDate()
{
    const QString form = QStringLiteral("hh:mm:ss dd/mm/yyyy");
    const QString rows = QStringLiteral("02:24:16 5/11/2026,96,59\n02:24:17 05/11/2026,95,60\n2:24:18 5/11/2026,94,61\n");
    const Result results[] = {
        parse(rows, 300, form),
        parse(QStringLiteral("DateTime,SpO2,Pulse\n") + rows, 300, form),
        parse(form + QStringLiteral(",SpO2,Pulse\n") + rows),
    };
    for (const Result &r : results) {
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.badRows, 0);
        QCOMPARE(r.recordings.size(), 1);
        QCOMPARE(r.recordings.first().samples.size(), 3);
        QCOMPARE(r.recordings.first().start(), local(2026, 11, 5, 2, 24, 16));
        QCOMPARE(r.recordings.first().end(), local(2026, 11, 5, 2, 24, 18));
    }
    // the day is optional-zero in the other forms as well
    for (const QString &f : { QStringLiteral("dd/mm/yyyy hh:mm:ss"), QStringLiteral("dd.mm.yyyy hh:mm:ss") }) {
        const QString sep = f.mid(2, 1);
        for (const QString &day : { QStringLiteral("5"), QStringLiteral("05") }) {
            const QString row = day + sep + QStringLiteral("11") + sep + QStringLiteral("2026 02:24:16,96,59\n");
            QCOMPARE(parse(row, 300, f).recordings.value(0).start(), local(2026, 11, 5, 2, 24, 16));
            QCOMPARE(parse(f + QStringLiteral(",SpO2,Pulse\n") + row).recordings.value(0).start(), local(2026, 11, 5, 2, 24, 16));
        }
    }
    // AM/PM, no seconds, and month first when the header says so
    const Result us = parse(QStringLiteral("hh:mm mm/dd/yyyy,SpO2,Pulse\n11:58 PM 11/5/2026,96,59\n"));
    QVERIFY2(us.ok(), qPrintable(us.error));
    QCOMPARE(us.recordings.first().start(), local(2026, 11, 5, 23, 58, 0));
    // without the form, still not guessed
    QVERIFY(!parse(QStringLiteral("DateTime,SpO2,Pulse\n") + rows).ok());
}

// ViHealth puts the time first (from !190): a month's name is read as it is; with numbers only,
// the message says which formats to choose from.
void CsvOximetryTests::testViHealthDates()
{
    const Result named = parse(QStringLiteral(
        "Time,Oxygen Level,Pulse Rate,Motion,O2 Reminder,PR Reminder\n"
        "22:01:25 Nov 05 2026,98,63,0,0,0\n"
        "22:01:26 Nov 5 2026,97,62,4,0,0\n"));
    QVERIFY2(named.ok(), qPrintable(named.error));
    QCOMPARE(named.badRows, 0);
    const Recording &rec = named.recordings.first();
    QCOMPARE(rec.start(), local(2026, 11, 5, 22, 1, 25));
    QCOMPARE(rec.end(), local(2026, 11, 5, 22, 1, 26));
    QCOMPARE(rec.samples[1].spo2, 97);
    QCOMPARE(rec.samples[1].pulse, 62);
    QCOMPARE(rec.samples[1].motion, 4.0);

    const QString numeric = QStringLiteral("Time,Oxygen Level,Pulse Rate,Motion\r\n22:01:25 05/11/2026,98,63,0\r\n");
    const Result automatic = parse(numeric);
    QVERIFY(!automatic.ok());
    QVERIFY2(automatic.error.contains(QStringLiteral("hh:mm:ss dd/mm/yyyy")), qPrintable(automatic.error));
    QVERIFY2(automatic.error.contains(QStringLiteral("hh:mm:ss mm/dd/yyyy")), qPrintable(automatic.error));
    QCOMPARE(parse(numeric, 300, QStringLiteral("hh:mm:ss dd/mm/yyyy")).recordings.value(0).start(), local(2026, 11, 5, 22, 1, 25));
    QCOMPARE(parse(numeric, 300, QStringLiteral("hh:mm:ss mm/dd/yyyy")).recordings.value(0).start(), local(2026, 5, 11, 22, 1, 25));
}

void CsvOximetryTests::testMotion()
{
    for (const QString &name : { QStringLiteral("Motion"), QStringLiteral("Movement"), QStringLiteral("MOVEMENT") }) {
        const Result r = parse(QStringLiteral("Time,%1,SpO2,Pulse\n").arg(name) + QStringLiteral(
            "2026-11-02 02:24:12,0,97,58\n"
            "2026-11-02 02:24:13,14,,\n"
            "2026-11-02 02:24:14,,96,59\n"
            "2026-11-02 02:24:15,--,96,59\n"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        const auto &s = r.recordings.first().samples;
        QCOMPARE(s.size(), 4);
        QCOMPARE(s[0].motion, 0.0);     // no movement is a reading
        QCOMPARE(s[1].motion, 14.0);
        QVERIFY(s[2].motion < 0);       // nothing recorded
        QVERIFY(s[3].motion < 0);
        QCOMPARE(s[0].spo2, 97);
        QCOMPARE(s[0].pulse, 58);
    }
    // optional: no such column, no movement, and a fourth column without a header isn't taken for it
    QVERIFY(parse(QStringLiteral("DateTime,SpO2,Pulse\n2026-11-02 02:24:12,97,58\n")).recordings.first().samples[0].motion < 0);
    QVERIFY(parse(QStringLiteral("2026-11-02 02:24:12,97,58,7\n")).recordings.first().samples[0].motion < 0);
}

void CsvOximetryTests::testMotionInSession()
{
    Machine mach(nullptr, 3);
    auto session = [&mach](const QString &rows) {
        const Result r = parse(QStringLiteral("DateTime,SpO2,Pulse,Motion\n") + rows);
        return std::unique_ptr<Session>(r.ok() ? CsvOximetry::buildSession(&mach, r.recordings.first()) : nullptr);
    };
    const auto s = session(QStringLiteral(
        "2026-11-02 02:24:10,97,58,0\n"
        "2026-11-02 02:24:11,97,58,0\n"
        "2026-11-02 02:24:12,97,58,5\n"
        "2026-11-02 02:24:13,97,58,\n"
        "2026-11-02 02:24:14,97,58,0\n"
        "2026-11-02 02:24:15,97,58,2\n"));
    QVERIFY(s != nullptr);
    const auto &lists = s->eventlist[POS_Movement];
    QCOMPARE(lists.size(), 2);                    // an empty field is a gap; 0 is not
    QCOMPARE(lists[0]->data(0), EventDataType(0));
    QCOMPARE(lists[0]->first(), s->first());
    QCOMPARE(lists[1]->data(0), EventDataType(0));
    QCOMPARE(s->Min(POS_Movement), EventDataType(0));
    QCOMPARE(s->Max(POS_Movement), EventDataType(5));
    QCOMPARE(s->eventlist[OXI_SPO2].size(), 1);

    // a stretch of nothing but zeros counts for the minimum, before or after a gap
    const QString still = QStringLiteral("2026-11-02 02:24:%1,97,58,0\n");
    const QString moving = QStringLiteral("2026-11-02 02:24:%1,97,58,5\n2026-11-02 02:24:%2,97,58,9\n");
    const QString gap = QStringLiteral("2026-11-02 02:24:20,97,58,\n");
    for (const QString &rows : { still.arg(10) + gap + moving.arg(30).arg(31), moving.arg(10).arg(11) + gap + still.arg(30) }) {
        const auto z = session(rows);
        QCOMPARE(z->eventlist[POS_Movement].size(), 2);
        QCOMPARE(z->Min(POS_Movement), EventDataType(0));
        QCOMPARE(z->Max(POS_Movement), EventDataType(9));
    }
    QCOMPARE(session(moving.arg(10).arg(11))->Min(POS_Movement), EventDataType(5));
    QCOMPARE(session(still.arg(10))->Max(POS_Movement), EventDataType(0));

    // decimals and large amounts keep their size
    const auto f = session(QStringLiteral("2026-11-02 02:24:10,97,58,0\n2026-11-02 02:24:11,97,58,0.35\n"));
    QVERIFY(qAbs(f->Max(POS_Movement) - 0.35) < 0.0005);
    const auto big = session(QStringLiteral("2026-11-02 02:24:10,97,58,0\n2026-11-02 02:24:11,97,58,60000\n"));
    QCOMPARE(big->Max(POS_Movement), EventDataType(60000));

    // no movement column, or an empty one: no movement graph
    QVERIFY(!session(QStringLiteral("2026-11-02 02:24:10,97,58,\n"))->eventlist.contains(POS_Movement));
}

void CsvOximetryTests::testComments()
{
    // before the header (with other separators and a byte-order mark), among the rows, and indented
    const Result r = parse(QStringLiteral(
        "\uFEFF# Exported by; some; program\n"
        "\n"
        "#2026-11-01 02:00:00,90,50\n"
        "DateTime,SpO2,Pulse\n"
        "2026-11-02 02:24:12,97,58\n"
        "# 2026-11-02 02:24:13,80,40\n"
        "  # note\n"
        "2026-11-02 02:24:14,96,59\n"
        "#\n"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(r.rows, 2);
    QCOMPARE(r.badRows, 0);
    QCOMPARE(r.recordings.first().samples.size(), 2);
    QCOMPARE(r.recordings.first().start(), local(2026, 11, 2, 2, 24, 12));

    // without a header; line numbers count the comments
    const Result bad = parse(QStringLiteral("# a\n2026-11-02 02:24:12,97,58\n2026-11-02 02:24:13,97,58\nfoo,97,58\n"));
    QVERIFY(bad.ok());
    QVERIFY2(bad.problems.value(0).contains(QStringLiteral("line 4")), qPrintable(bad.problems.value(0)));

    QVERIFY(!parse(QStringLiteral("# only\n# comments\n")).ok());
}
