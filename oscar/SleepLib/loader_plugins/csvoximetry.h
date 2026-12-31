/* CSV oximetry import
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef CSVOXIMETRY_H
#define CSVOXIMETRY_H

#include <QDateTime>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

class Machine;
class Session;

/*! \brief Oximetry from a CSV file: a date and time, SpO2 and pulse on each row.
 *
 *  Each row carries its own time, so any sampling rate works, including an irregular
 *  one. See Notes/Formats/Oximeters/CSV_OXIMETRY.md for the format:
 *
 *      DateTime,SpO2,Pulse
 *      2026-11-02 02:24:12,97,58
 *
 *  - The header is optional; with one, the columns can be in any order and the date
 *    and time can also be two columns ("Date", "Time").
 *  - Comma, semicolon or tab between fields.
 *  - Date and time as yyyy-MM-dd HH:mm[:ss[.zzz]], a "T" allowed between them, with an
 *    optional offset (+01:00, Z); without one it is local time. O2 Insight Pro's
 *    "10:59:17PM Jul 15, 2026" and ViHealth's "22:01:25 Nov 15 2026" are read too.
 *  - Dates in another order (12/11/2026) are read when the header names the form in place of
 *    the column's name: "mm/dd/yyyy hh:mm:ss" or "dd/mm/yyyy hh:mm:ss" (or two columns,
 *    "dd/mm/yyyy" and "hh:mm:ss"). Without that they are refused: which number is the month
 *    can't be told from the file.
 *    The time may also come first ("hh:mm:ss dd/mm/yyyy").
 *  - Any other form is read when it is given as a pattern (see DateFormat), which the wizard
 *    asks for; the header's form is then not used.
 *  - Fields in double quotes may hold the separator.
 *  - A column the header names "Motion" or "Movement" is read too; 0 is no movement, and an
 *    empty field is no reading.
 *  - A line that begins with # is a comment.
 *  - An empty field, 0, or a value out of range is no reading at that moment.
 *  - Rows may be out of order. A pause longer than the gap limit starts a new recording.
 */
namespace CsvOximetry {

extern const char *const LOADER_NAME;   //!< the machines' loader name, "CSVOximetry"

struct Sample
{
    QDateTime time;   //!< local time
    int spo2 = 0;     //!< 0: no reading
    int pulse = 0;    //!< 0: no reading
    double motion = -1;   //!< 0: no movement; below 0: no reading, or no such column
};

struct Recording
{
    QVector<Sample> samples;   //!< in time order
    QDateTime start() const { return samples.isEmpty() ? QDateTime() : samples.first().time; }
    QDateTime end() const { return samples.isEmpty() ? QDateTime() : samples.last().time; }
};

struct Result
{
    QList<Recording> recordings;
    QStringList problems;     //!< e.g. "line 214: date and time not understood" (the first few)
    int rows = 0;             //!< data rows read
    int badRows = 0;          //!< rows that couldn't be read
    int listedBadRows = 0;    //!< how many of them are named in problems
    int repeatedRows = 0;     //!< rows left out because a later row has the same time
    QString error;            //!< set if the file can't be used at all
    //! The file is the .txt Contec's software saves with each recording: the user's details, no readings.
    bool contecDetails = false;
    bool ok() const { return error.isEmpty(); }
};

/*! \brief A date and time format the user typed, such as "dd/mm/yyyy hh:mm:ss" or "MMM d, yyyy h:mm AP".
 *
 *  d day, m month, y year, h hour, m minute, s second, z fraction of a second, AP (or AM/PM, tt)
 *  the half of the day, mmm a month's name, ddd a weekday's name (ignored). Capitals make no
 *  difference: as in a spreadsheet, m is the minute right after the hour or right before the
 *  second, else the month. Text in single quotes and all other characters stand for themselves.
 *  Reading is lenient about leading zeros, spaces, and missing seconds. */
class DateFormat
{
  public:
    explicit DateFormat(const QString &pattern = QString());
    bool isEmpty() const { return m_pattern.isEmpty(); }
    QString pattern() const { return m_pattern; }
    QString error() const { return m_error; }        //!< why the pattern can't be used; empty if it can
    QDateTime read(const QString &text) const;       //!< local time; invalid if text doesn't fit
    QString write(const QDateTime &when) const;      //!< when in this format (for an example)

  private:
    enum Kind { Literal, Day, Weekday, Month, MonthName, Year, Hour, Minute, Second, Fraction, Half };
    struct Token { Kind kind; int width; QString text; };
    QString m_pattern;
    QString m_error;
    QList<Token> m_tokens;
    QList<Kind> m_groups;          //!< what each capture group of m_re holds
    QRegularExpression m_re;
};

/*! Reads a file; recordings are split where readings pause for more than gapSeconds. With a
 *  dateFormat, dates are read in that format (yyyy-MM-dd is still read as well). */
Result read(const QString &path, int gapSeconds = 300, const QString &dateFormat = QString());
//! The same from text (for the unit tests).
Result parse(const QString &text, int gapSeconds = 300, const QString &dateFormat = QString());

/*! The machine for this import: the generic "Oximeter (CSV)" one if name is empty,
 *  otherwise one of that name, created the first time. */
Machine *machine(const QString &name);

/*! A session of mach holding rec's readings at their own times, with the summaries
 *  OSCAR shows; not yet added to the machine. Null if rec has no readings. */
Session *buildSession(Machine *mach, const Recording &rec);

} // namespace CsvOximetry

#endif // CSVOXIMETRY_H
