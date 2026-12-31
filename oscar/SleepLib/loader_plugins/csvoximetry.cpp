/* CSV oximetry import
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include <algorithm>
#include <cmath>

#include <QCoreApplication>
#include <QFile>
#include <QLocale>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStringConverter>
#include <QTextStream>
#include <QTimeZone>

#include "csvoximetry.h"
#include "SleepLib/calcs.h"
#include "SleepLib/machine.h"
#include "SleepLib/profiles.h"
#include "SleepLib/session.h"

namespace CsvOximetry {

const char *const LOADER_NAME = "CSVOximetry";

static QString tr(const char *text)
{
    return QCoreApplication::translate("CsvOximetry", text);
}

static const int MAX_PROBLEMS = 10;

//! The field separator: whichever of tab, semicolon and comma the line has most of.
static QChar separatorOf(const QString &line)
{
    const int tabs = int(line.count(QLatin1Char('\t')));
    const int semis = int(line.count(QLatin1Char(';')));
    const int commas = int(line.count(QLatin1Char(',')));
    if (tabs > 0 && tabs >= semis && tabs >= commas) {
        return QLatin1Char('\t');
    }
    if (semis > commas) {
        return QLatin1Char(';');
    }
    return QLatin1Char(',');
}

//! The fields of a line. A field in double quotes may hold the separator (O2 Insight
//! Pro's "10:59:17PM Jul 15, 2026"); "" inside quotes is a quote.
static QStringList splitFields(const QString &line, QChar sep)
{
    QStringList fields;
    QString field;
    bool quoted = false;
    for (int i = 0; i < line.size(); i++) {
        const QChar c = line[i];
        if (quoted) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < line.size() && line[i + 1] == QLatin1Char('"')) {
                    field += c;
                    i++;
                } else {
                    quoted = false;
                }
            } else {
                field += c;
            }
        } else if (c == QLatin1Char('"')) {
            quoted = true;
        } else if (c == sep) {
            fields << field.trimmed();
            field.clear();
        } else {
            field += c;
        }
    }
    fields << field.trimmed();
    return fields;
}

//! Other layouts seen in exports, read with English month names: O2 Insight Pro writes
//! "10:59:17PM Jul 15, 2026", ViHealth "22:01:25 Nov 15 2026".
static QDateTime parseOtherDateTime(const QString &text)
{
    static const char *const FORMATS[] = {
        "hh:mm:ssAP MMM d, yyyy", "hh:mm:ss AP MMM d, yyyy", "hh:mm:ssAP MMM d yyyy",
        "HH:mm:ss MMM d yyyy", "HH:mm:ss MMM d, yyyy",
        "MMM d, yyyy hh:mm:ssAP", "MMM d, yyyy hh:mm:ss AP", "MMM d, yyyy HH:mm:ss",
    };
    const QString t = text.simplified();
    for (const char *f : FORMATS) {
        const QDateTime dt = QLocale::c().toDateTime(t, QString::fromLatin1(f));
        if (dt.isValid()) {
            return dt;
        }
    }
    return QDateTime();
}

//! yyyy-MM-dd HH:mm[:ss[.zzz]], "T" or space between, optional offset; local time.
static QDateTime parseDateTime(QString text)
{
    text = text.trimmed();
    static const QRegularExpression re(QStringLiteral(
        "^(\\d{4})-(\\d{1,2})-(\\d{1,2})[T ](\\d{1,2}):(\\d{2})(?::(\\d{2})(?:[.,](\\d{1,3})\\d*)?)?"
        "\\s*(Z|[+-]\\d{2}:?\\d{2})?$"), QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch()) {
        return parseOtherDateTime(text);
    }
    const QDate date(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt());
    QString ms = m.captured(7);
    while (!ms.isEmpty() && ms.size() < 3) {
        ms += QLatin1Char('0');
    }
    const QTime time(m.captured(4).toInt(), m.captured(5).toInt(), m.captured(6).toInt(), ms.toInt());
    if (!date.isValid() || !time.isValid()) {
        return QDateTime();
    }
    const QString zone = m.captured(8);
    if (zone.isEmpty()) {
        return QDateTime(date, time);   // local time, as oximeters record it
    }
    int offset = 0;
    if (zone.compare(QLatin1String("Z"), Qt::CaseInsensitive) != 0) {
        QString digits = zone.mid(1);
        digits.remove(QLatin1Char(':'));
        offset = (digits.left(2).toInt() * 60 + digits.mid(2, 2).toInt()) * 60;
        if (zone.startsWith(QLatin1Char('-'))) {
            offset = -offset;
        }
    }
    return QDateTime(date, time, QTimeZone(offset)).toLocalTime();
}

//! The order of day, month and year that a header names ("mm/dd/yyyy hh:mm:ss"): three of 'd',
//! 'm' and 'y', or empty when the header field names no such form.
static QString dateOrderIn(const QString &header)
{
    static const QRegularExpression re(QStringLiteral(
        "(d{1,2}|m{1,2}|y{2,4})\\s*[/.\\-]\\s*(d{1,2}|m{1,2}|y{2,4})\\s*[/.\\-]\\s*(d{1,2}|m{1,2}|y{2,4})"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(header);
    if (!m.hasMatch()) {
        return QString();
    }
    const QString order = QString(m.captured(1).at(0)) + m.captured(2).at(0) + m.captured(3).at(0);
    const QString o = order.toLower();
    if (o.count(QLatin1Char('d')) != 1 || o.count(QLatin1Char('m')) != 1 || o.count(QLatin1Char('y')) != 1) {
        return QString();
    }
    return o;
}

//! A date in the order the header named, and the time after or before it: "12/11/2026 0:34:16",
//! "11.12.2026 00:34", "12/11/26 12:34:16 AM", "0:34:16 12/11/2026". Local time.
static QDateTime parseOrderedDateTime(const QString &text, const QString &order)
{
    static const QRegularExpression re(QStringLiteral(
        "^(\\d{1,4})\\s*[/.\\-]\\s*(\\d{1,4})\\s*[/.\\-]\\s*(\\d{1,4})[T ,]+(\\d{1,2}):(\\d{2})"
        "(?::(\\d{2})(?:[.,](\\d{1,3})\\d*)?)?\\s*(a\\.?m\\.?|p\\.?m\\.?)?$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression timeFirst(QStringLiteral(
        "^(\\d{1,2}:[\\d:.,]*\\d\\s*(?:[ap]\\.?m\\.?)?)[ ,]+(\\d{1,4}\\s*[/.\\-].*)$"),
        QRegularExpression::CaseInsensitiveOption);
    QString t = text.simplified();
    const QRegularExpressionMatch swapped = timeFirst.match(t);
    if (swapped.hasMatch()) {
        t = swapped.captured(2) + QLatin1Char(' ') + swapped.captured(1);
    }
    const QRegularExpressionMatch m = re.match(t);
    if (!m.hasMatch() || order.size() != 3) {
        return QDateTime();
    }
    int day = 0, month = 0, year = 0;
    for (int i = 0; i < 3; i++) {
        const QString part = m.captured(i + 1);
        const int v = part.toInt();
        if (order[i] == QLatin1Char('d')) {
            day = v;
        } else if (order[i] == QLatin1Char('m')) {
            month = v;
        } else {
            year = part.size() <= 2 ? 2000 + v : v;
        }
    }
    int hour = m.captured(4).toInt();
    const QString half = m.captured(8).toLower();
    if (!half.isEmpty()) {
        if (hour < 1 || hour > 12) {
            return QDateTime();
        }
        hour = hour % 12 + (half.startsWith(QLatin1Char('p')) ? 12 : 0);
    }
    QString ms = m.captured(7);
    while (!ms.isEmpty() && ms.size() < 3) {
        ms += QLatin1Char('0');
    }
    const QDate date(year, month, day);
    const QTime time(hour, m.captured(5).toInt(), m.captured(6).toInt(), ms.toInt());
    if (!date.isValid() || !time.isValid()) {
        return QDateTime();
    }
    return QDateTime(date, time);
}

DateFormat::DateFormat(const QString &pattern) : m_pattern(pattern.trimmed())
{
    if (m_pattern.isEmpty()) {
        return;
    }
    // Split the pattern into fields and the text between them.
    auto literal = [this](const QString &text) {
        if (!m_tokens.isEmpty() && m_tokens.last().kind == Literal) {
            m_tokens.last().text += text;
        } else {
            m_tokens.append({ Literal, 0, text });
        }
    };
    static const QRegularExpression halfRe(QStringLiteral("^(am/pm|a/p|ap|tt)"), QRegularExpression::CaseInsensitiveOption);
    const QString &p = m_pattern;
    for (int i = 0; i < p.size(); ) {
        if (p[i] == QLatin1Char('\'')) {
            const int end = int(p.indexOf(QLatin1Char('\''), i + 1));
            if (end < 0) {
                m_error = tr("A quote (') is not closed.");
                return;
            }
            literal(end == i + 1 ? QStringLiteral("'") : p.mid(i + 1, end - i - 1));
            i = end + 1;
            continue;
        }
        const QRegularExpressionMatch half = halfRe.match(p.mid(i));
        if (half.hasMatch()) {
            m_tokens.append({ Half, int(half.capturedLength()), QString() });
            i += int(half.capturedLength());
            continue;
        }
        const QChar c = p[i].toLower();
        int width = 1;
        while (i + width < p.size() && p[i + width].toLower() == c) {
            width++;
        }
        int most = 2;
        if (c == QLatin1Char('d')) {
            m_tokens.append({ width >= 3 ? Weekday : Day, width, QString() });
            most = 4;
        } else if (c == QLatin1Char('m')) {
            m_tokens.append({ width >= 3 ? MonthName : Month, width, QString() });
            most = 4;
        } else if (c == QLatin1Char('y')) {
            m_tokens.append({ Year, width, QString() });
            most = 4;
        } else if (c == QLatin1Char('h')) {
            m_tokens.append({ Hour, width, QString() });
        } else if (c == QLatin1Char('s')) {
            m_tokens.append({ Second, width, QString() });
        } else if (c == QLatin1Char('z')) {
            m_tokens.append({ Fraction, width, QString() });
            most = 3;
        } else {
            // "T" between date and time stands for itself; other letters are most likely a mistake.
            if (c.isLetter() && c != QLatin1Char('t')) {
                m_error = tr("\"%1\" is not a letter of a date and time format. Put text in single quotes.").arg(p[i]);
                return;
            }
            literal(p.mid(i, width));
            most = width;
        }
        if (width > most || (c == QLatin1Char('y') && width != 2 && width != 4)) {
            m_error = tr("\"%1\" is not a part of a date and time format.").arg(p.mid(i, width));
            return;
        }
        i += width;
    }

    // "m" right after the hour or right before the second is the minute.
    auto neighbour = [this](int i, int step) {
        for (i += step; i >= 0 && i < m_tokens.size(); i += step) {
            if (m_tokens[i].kind != Literal) {
                return m_tokens[i].kind;
            }
        }
        return Literal;
    };
    for (int i = 0; i < m_tokens.size(); i++) {
        if (m_tokens[i].kind == Month && (neighbour(i, -1) == Hour || neighbour(i, 1) == Second)) {
            m_tokens[i].kind = Minute;
        }
    }

    auto count = [this](Kind kind) {
        return std::count_if(m_tokens.cbegin(), m_tokens.cend(), [kind](const Token &t) { return t.kind == kind; });
    };
    if (count(Day) != 1 || count(Month) + count(MonthName) != 1 || count(Year) != 1) {
        m_error = tr("The format needs the day (dd), the month (mm) and the year (yyyy), once each.");
        return;
    }
    if (count(Hour) != 1 || count(Minute) != 1 || count(Second) > 1 || count(Fraction) > 1 || count(Half) > 1) {
        m_error = tr("The format needs the hour (hh) and the minutes (mm), and can have the seconds (ss), once each.");
        return;
    }

    // The expression that reads it. Numbers can lack their leading zero, except where nothing
    // separates them from the next number (yyyymmddhhmmss).
    auto isNumber = [this](int i) {
        if (i < 0 || i >= m_tokens.size()) {
            return false;
        }
        const Kind k = m_tokens[i].kind;
        return k != Literal && k != Weekday && k != MonthName && k != Half;
    };
    auto literalRe = [](const QString &text) {
        QString re;
        for (const QChar c : text) {
            re += c.isSpace() ? QStringLiteral("\\s*") : QRegularExpression::escape(QString(c));
        }
        return re;
    };
    QString re = QStringLiteral("^\\s*");
    for (int i = 0; i < m_tokens.size(); i++) {
        const Token &t = m_tokens[i];
        const bool tight = isNumber(i - 1) || isNumber(i + 1);
        const bool secondNext = i + 1 < m_tokens.size() && m_tokens[i + 1].kind == Second;
        const bool fractionNext = i + 1 < m_tokens.size() && m_tokens[i + 1].kind == Fraction;
        switch (t.kind) {
        case Literal:
            if (secondNext || fractionNext) {
                break;   // read with the number after it, as both can be missing
            }
            re += literalRe(t.text);
            break;
        case Weekday:
            re += QStringLiteral("[^\\W\\d_]+\\.?");
            break;
        case MonthName:
            re += QStringLiteral("([^\\W\\d_]+)\\.?");
            m_groups << MonthName;
            break;
        case Year:
            re += tight ? QStringLiteral("(\\d{%1})").arg(t.width) : QStringLiteral("(\\d{4}|\\d{2})");
            m_groups << Year;
            break;
        case Half:
            re += QStringLiteral("\\s*([ap])\\.?(?:m\\.?)?");
            m_groups << Half;
            break;
        case Second:
        case Fraction: {
            const QString digits = t.kind == Fraction ? QStringLiteral("(\\d{1,9})")
                                 : tight ? QStringLiteral("(\\d{2})") : QStringLiteral("(\\d{1,2})");
            if (i > 0 && m_tokens[i - 1].kind == Literal) {
                re += QStringLiteral("(?:") + literalRe(m_tokens[i - 1].text) + digits + QStringLiteral(")?");
            } else {
                re += digits;
            }
            m_groups << t.kind;
            if (t.kind == Second && count(Fraction) == 0) {
                re += QStringLiteral("(?:[.,]\\d+)?");
            }
            break;
        }
        default:
            re += tight ? QStringLiteral("(\\d{2})") : QStringLiteral("(\\d{1,2})");
            m_groups << t.kind;
        }
    }
    if (count(Half) == 0) {
        re += QStringLiteral("(?:\\s*([ap])\\.?m\\.?)?");   // said by the file, though not by the format
        m_groups << Half;
    }
    m_re = QRegularExpression(re + QStringLiteral("\\s*$"), QRegularExpression::CaseInsensitiveOption
                                                                | QRegularExpression::UseUnicodePropertiesOption);
}

//! A month's number from its name or short name, in English or the computer's language; 0 if none.
static int monthNamed(QString name)
{
    name.remove(QLatin1Char('.'));
    for (const QLocale &locale : { QLocale::c(), QLocale::system(), QLocale() }) {
        for (int month = 1; month <= 12; month++) {
            for (QLocale::FormatType form : { QLocale::ShortFormat, QLocale::LongFormat }) {
                for (QString known : { locale.monthName(month, form), locale.standaloneMonthName(month, form) }) {
                    if (known.remove(QLatin1Char('.')).compare(name, Qt::CaseInsensitive) == 0) {
                        return month;
                    }
                }
            }
        }
    }
    return 0;
}

QDateTime DateFormat::read(const QString &text) const
{
    if (isEmpty() || !m_error.isEmpty()) {
        return QDateTime();
    }
    const QRegularExpressionMatch m = m_re.match(text);
    if (!m.hasMatch()) {
        return QDateTime();
    }
    int day = 0, month = 0, year = 0, hour = 0, minute = 0, second = 0, ms = 0;
    QString half;
    for (int i = 0; i < m_groups.size(); i++) {
        const QString part = m.captured(i + 1);
        switch (m_groups[i]) {
        case Day:       day = part.toInt(); break;
        case Month:     month = part.toInt(); break;
        case MonthName: month = monthNamed(part); break;
        case Year:      year = part.size() == 2 ? 2000 + part.toInt() : part.toInt(); break;
        case Hour:      hour = part.toInt(); break;
        case Minute:    minute = part.toInt(); break;
        case Second:    second = part.toInt(); break;
        case Fraction:  ms = part.leftJustified(3, QLatin1Char('0'), true).toInt(); break;
        case Half:      half = part.toLower(); break;
        default:        break;
        }
    }
    if (!half.isEmpty()) {
        if (hour < 1 || hour > 12) {
            return QDateTime();
        }
        hour = hour % 12 + (half == QLatin1String("p") ? 12 : 0);
    }
    const QDate date(year, month, day);
    const QTime time(hour, minute, second, ms);
    return date.isValid() && time.isValid() ? QDateTime(date, time) : QDateTime();
}

QString DateFormat::write(const QDateTime &when) const
{
    const QDate date = when.date();
    const QTime time = when.time();
    const bool twelve = std::any_of(m_tokens.cbegin(), m_tokens.cend(), [](const Token &t) { return t.kind == Half; });
    auto number = [](int value, int width) { return QString::number(value).rightJustified(width, QLatin1Char('0')); };
    QString out;
    for (const Token &t : m_tokens) {
        const auto form = t.width == 3 ? QLocale::ShortFormat : QLocale::LongFormat;
        switch (t.kind) {
        case Literal:   out += t.text; break;
        case Day:       out += number(date.day(), t.width); break;
        case Weekday:   out += QLocale::c().dayName(date.dayOfWeek(), form); break;
        case Month:     out += number(date.month(), t.width); break;
        case MonthName: out += QLocale::c().monthName(date.month(), form); break;
        case Year:      out += number(t.width == 2 ? date.year() % 100 : date.year(), t.width); break;
        case Hour:      out += number(twelve ? (time.hour() + 11) % 12 + 1 : time.hour(), t.width); break;
        case Minute:    out += number(time.minute(), t.width); break;
        case Second:    out += number(time.second(), t.width); break;
        case Fraction:  out += number(time.msec(), 3).left(t.width); break;
        case Half:      out += time.hour() < 12 ? QStringLiteral("AM") : QStringLiteral("PM"); break;
        }
    }
    return out;
}

//! A reading, or 0 for none (empty, not a number, or out of range).
static int reading(const QString &field, int low, int high)
{
    bool ok = false;
    const double v = QString(field).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    if (!ok || v < low || v > high) {
        return 0;
    }
    return int(v + 0.5);
}

//! An amount of movement, 0 or more in the oximeter's own unit; -1 for none (empty or not a number).
static double motionReading(const QString &field)
{
    bool ok = false;
    const double v = QString(field).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    return ok && std::isfinite(v) && v >= 0 ? v : -1;
}

//! Whether a line is a comment: it begins with #.
static bool isComment(const QString &line)
{
    return line.trimmed().startsWith(QLatin1Char('#'));
}

//! Whether lines, from the first with content, are the details Contec's software saves beside a
//! recording: "name=", "sex=" ... "startTime=2018-12-03 23:26:10", "length=31354".
static bool isContecDetails(const QStringList &lines, int first)
{
    if (!lines[first].startsWith(QLatin1String("name="))) {
        return false;
    }
    bool start = false, length = false;
    for (const QString &line : lines.mid(first, 30)) {
        start = start || line.startsWith(QLatin1String("startTime="));
        length = length || line.startsWith(QLatin1String("length="));
    }
    return start && length;
}

Result parse(const QString &text, int gapSeconds, const QString &dateFormat)
{
    Result result;
    const DateFormat format(dateFormat);
    if (!format.error().isEmpty()) {
        result.error = tr("The date and time format \"%1\" can't be used: %2").arg(format.pattern(), format.error());
        return result;
    }
    QStringList lines = text.split(QRegularExpression(QStringLiteral("\\r\\n|\\n|\\r")));

    if (lines[0].startsWith(QChar(0xFEFF))) {
        lines[0].remove(0, 1);
    }

    // The first line with content, comments aside, decides the separator and whether there is a header.
    int first = 0;
    bool comments = false;
    while (first < lines.size() && (lines[first].trimmed().isEmpty() || isComment(lines[first]))) {
        comments = comments || isComment(lines[first]);
        first++;
    }
    if (first >= lines.size()) {
        result.error = comments ? tr("The file has no readings.") : tr("The file is empty.");
        return result;
    }
    if (isContecDetails(lines, first)) {
        result.contecDetails = true;
        result.error = tr("The file holds details of a recording, but no readings.");
        return result;
    }
    const QChar sep = separatorOf(lines[first]);
    int colDate = -1, colTime = -1, colDateTime = 0, colSpo2 = 1, colPulse = 2, colMotion = -1;
    QString dateOrder;   // "mdy", "dmy" ...: set when the header names the form of its dates
    const QStringList head = splitFields(lines[first], sep);
    // A first line whose other fields are numbers is a row of readings even when its date and
    // time is not understood: it is then reported as such, not as a header without column names.
    auto isNumber = [](const QString &f) {
        bool ok = false;
        QString(f).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        return ok;
    };
    const bool firstIsReadings = head.size() >= 3 && isNumber(head[1]) && isNumber(head[2]);
    if (!head.isEmpty() && !format.read(head.first()).isValid() && !parseDateTime(head.first()).isValid()
        && !firstIsReadings) {
        // A header: find the columns by name.
        colDateTime = colSpo2 = colPulse = -1;
        for (int i = 0; i < head.size(); i++) {
            const QString h = head[i].toLower().remove(QLatin1Char(' ')).remove(QLatin1Char('_'));
            // The date column can be named by the form of its dates ("mm/dd/yyyy hh:mm:ss"), which
            // says which number is the month; a time column by "hh:mm:ss".
            static const QRegularExpression timeForm(QStringLiteral("^h{1,2}:m{1,2}(:s{1,2})?(ap|am/pm|a)?$"));
            const QString order = dateOrderIn(head[i]);
            if (!order.isEmpty() && dateOrder.isEmpty()) {
                dateOrder = order;
                if (h.contains(QLatin1Char(':'))) {
                    colDateTime = i;
                } else {
                    colDate = i;
                }
                continue;
            }
            if (colTime < 0 && timeForm.match(h).hasMatch()) {
                colTime = i;
                continue;
            }
            if (h.startsWith(QLatin1String("motion")) || h.startsWith(QLatin1String("movement"))) {
                if (colMotion < 0) {
                    colMotion = i;
                }
                continue;
            }
            if (colSpo2 < 0 && (h.contains(QLatin1String("spo2")) || h.contains(QLatin1String("sat"))
                                || h.contains(QLatin1String("oxygen")) || h == QLatin1String("o2"))) {
                colSpo2 = i;
            } else if (colPulse < 0 && (h.contains(QLatin1String("pulse")) || h.contains(QLatin1String("heart"))
                                        || h == QLatin1String("pr") || h == QLatin1String("hr")
                                        || h.startsWith(QLatin1String("pr(")) || h.startsWith(QLatin1String("hr("))
                                        || h.contains(QLatin1String("bpm")))) {
                colPulse = i;
            } else if (h.contains(QLatin1String("date")) && h.contains(QLatin1String("time"))) {
                colDateTime = i;
            } else if (h.contains(QLatin1String("date")) && colDate < 0) {
                colDate = i;
            } else if (h.contains(QLatin1String("time")) && colTime < 0) {
                colTime = i;
            }
        }
        if (colDateTime < 0 && colDate >= 0 && colTime < 0) {
            colDateTime = colDate;   // one "Date" column holding date and time
            colDate = -1;
        }
        if (colDateTime < 0 && colDate < 0 && colTime >= 0) {
            colDateTime = colTime;   // one "Time" column holding date and time
            colTime = -1;
        }
        const bool haveTime = colDateTime >= 0 || (colDate >= 0 && colTime >= 0);
        if (!haveTime || colSpo2 < 0 || colPulse < 0) {
            result.error = tr("The header doesn't name the columns OSCAR needs: date and time, SpO2 and pulse.");
            return result;
        }
        first++;
    }

    QVector<Sample> samples;
    QString firstBadWhen;     // the first date and time that was not understood, and its line
    int firstBadLine = 0;
    for (int n = first; n < lines.size(); n++) {
        if (lines[n].trimmed().isEmpty() || isComment(lines[n])) {
            continue;
        }
        result.rows++;
        const QStringList f = splitFields(lines[n], sep);
        auto field = [&f](int i) { return (i >= 0 && i < f.size()) ? f[i] : QString(); };
        const QString when = colDateTime >= 0 ? field(colDateTime)
                                              : field(colDate) + QLatin1Char(' ') + field(colTime);
        Sample s;
        if (!format.isEmpty()) {
            // The user's format decides; the header's is not tried on dates that don't fit it,
            // as that would read some rows day first and others month first.
            s.time = format.read(when);
        } else if (!dateOrder.isEmpty()) {
            s.time = parseOrderedDateTime(when, dateOrder);
        }
        if (!s.time.isValid()) {
            s.time = parseDateTime(when);
        }
        if (!s.time.isValid()) {
            result.badRows++;
            if (firstBadLine == 0) {
                firstBadLine = n + 1;
                firstBadWhen = when;
            }
            if (result.listedBadRows < MAX_PROBLEMS) {
                result.listedBadRows++;
                result.problems << tr("line %1: date and time not understood (\"%2\")").arg(n + 1).arg(when);
            }
            continue;
        }
        s.spo2 = reading(field(colSpo2), 50, 100);
        s.pulse = reading(field(colPulse), 20, 250);   // 255 is a common "no reading"
        s.motion = motionReading(field(colMotion));
        samples.append(s);
    }

    // A row is only refused for its date and time, so say which one and what is read.
    static const QRegularExpression timeFirst(QStringLiteral(
        "^\\s*\\d{1,2}:\\d{2}(?::\\d{2})?\\s+\\d{1,2}/\\d{1,2}/\\d{4}\\s*$"));
    QString wanted;
    if (!format.isEmpty()) {
        wanted = tr("line %1 has \"%2\", which does not fit the date and time format \"%3\"")
                     .arg(QString::number(firstBadLine), firstBadWhen, format.pattern());
    } else if (timeFirst.match(firstBadWhen).hasMatch()) {
        wanted = tr("line %1 has \"%2\". In the Oximetry Wizard, choose the date and time format hh:mm:ss dd/mm/yyyy "
                    "if the day comes first, or type hh:mm:ss mm/dd/yyyy if the month comes first")
                     .arg(QString::number(firstBadLine), firstBadWhen);
    } else {
        wanted = tr("line %1 has \"%2\". OSCAR reads 2026-11-02 02:24:16 (year-month-day). For another form, set the "
                    "date and time format in the Oximetry Wizard, for example mm/dd/yyyy hh:mm:ss or "
                    "dd/mm/yyyy hh:mm:ss").arg(QString::number(firstBadLine), firstBadWhen);
    }
    if (samples.isEmpty()) {
        result.error = result.rows == 0 ? tr("The file has no readings.")
                                        : tr("None of the rows could be read: %1.").arg(wanted);
        return result;
    }
    if (result.badRows * 2 > result.rows) {
        result.error = tr("Most rows could not be read: %1. Is this the right kind of file?").arg(wanted);
        return result;
    }

    // Time order; a repeated time keeps its last row.
    std::stable_sort(samples.begin(), samples.end(),
                     [](const Sample &a, const Sample &b) { return a.time < b.time; });
    QVector<Sample> unique;
    for (const Sample &s : samples) {
        if (!unique.isEmpty() && unique.last().time == s.time) {
            unique.last() = s;
        } else {
            unique.append(s);
        }
    }
    // Many rows on one time: most often a file of one reading a second whose times lost their
    // seconds (a spreadsheet does that when it saves the file again).
    result.repeatedRows = int(samples.size() - unique.size());
    if (result.repeatedRows * 2 > samples.size()) {
        result.problems << tr("%1 of %2 rows have the same time as another row, and only the last row for each time "
                              "is kept. If the file has a reading every second, its times need their seconds "
                              "(02:24:16, not 02:24).").arg(result.repeatedRows).arg(samples.size());
    }

    // Split where the readings pause for longer than the gap limit.
    Recording rec;
    for (const Sample &s : unique) {
        if (!rec.samples.isEmpty() && rec.samples.last().time.secsTo(s.time) > gapSeconds) {
            result.recordings << rec;
            rec = Recording();
        }
        rec.samples.append(s);
    }
    result.recordings << rec;

    // A recording without a single reading is of no use.
    for (int i = result.recordings.size() - 1; i >= 0; i--) {
        const auto &smp = result.recordings[i].samples;
        const bool any = std::any_of(smp.begin(), smp.end(), [](const Sample &s) { return s.spo2 > 0 || s.pulse > 0; });
        if (!any) {
            result.recordings.removeAt(i);
        }
    }
    if (result.recordings.isEmpty()) {
        result.error = tr("The file has no SpO2 or pulse readings.");
    }
    return result;
}

Result read(const QString &path, int gapSeconds, const QString &dateFormat)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        Result r;
        r.error = tr("Could not open the file: %1").arg(file.errorString());
        return r;
    }
    QTextStream in(&file);
    in.setEncoding(QStringConverter::Utf8);
    return parse(in.readAll(), gapSeconds, dateFormat);
}

Machine *machine(const QString &rawName)
{
    const QString name = rawName.trimmed();
    for (Machine *m : p_profile->GetMachines(MT_OXIMETER)) {
        if (m->loaderName() == QLatin1String(LOADER_NAME) && m->serial() == name) {
            return m;
        }
    }
    // A fresh ID: Profile::CreateMachine() would otherwise reuse the ID of any earlier
    // CSV machine's data folder, merging two named oximeters into one.
    MachineID id = 0;
    bool taken = true;
    while (taken) {
        id = QRandomGenerator::global()->generate();
        taken = (id == 0);
        for (Machine *m : p_profile->GetMachines()) {
            taken = taken || m->id() == id;
        }
    }
    MachineInfo info(MT_OXIMETER, 0, QString::fromLatin1(LOADER_NAME), tr("Oximeter"),
                     name.isEmpty() ? tr("CSV import") : name, QString(), name, tr("CSV"),
                     QDateTime::currentDateTime(), 1);
    return p_profile->CreateMachine(info, id);
}

//! Adds a channel's readings as events at their own times, ending a section at a gap. value gives a
//! sample's reading, already divided by gain, or a number below 0 for none.
template <typename Value>
static void addChannel(Session *session, ChannelID code, const QVector<Sample> &samples, Value value,
                       EventDataType gain = 1.0)
{
    EventList *el = nullptr;
    int last = -1;
    qint64 lastTime = 0;
    for (const Sample &s : samples) {
        const qint64 t = s.time.toMSecsSinceEpoch();
        const int v = value(s);
        if (v >= 0) {
            if (!el) {
                el = session->AddEventList(code, EVL_Event, gain);
            }
            if (v != last) {
                if (last >= 0) {
                    el->AddEvent(t, last);
                }
                el->AddEvent(t, v);
            }
            lastTime = t;
        } else if (last >= 0) {
            el->AddEvent(t, last);   // end the section where the readings stop
            session->setLast(code, t);
            // The next reading starts a new list, so the dropout stays a gap rather than
            // being bridged on the graph and carried through by the statistics.
            el = nullptr;
        }
        last = v;
    }
    if (el && last >= 0) {
        el->AddEvent(lastTime, last);
        session->setLast(code, lastTime);
    }
}

//! Adds the movement, if the file has it. Events hold whole numbers up to 32767: amounts with
//! decimals (0.35) or larger ones are stored in steps that fit.
static bool addMotion(Session *session, const QVector<Sample> &samples)
{
    double most = -1;
    bool whole = true;
    for (const Sample &s : samples) {
        most = std::max(most, s.motion);
        whole = whole && s.motion == std::floor(s.motion);
    }
    if (most < 0) {
        return false;
    }
    double gain = whole ? 1.0 : 0.001;
    while (most / gain > 32767) {
        gain *= 10;
    }
    addChannel(session, POS_Movement, samples,
               [gain](const Sample &s) { return s.motion < 0 ? -1 : int(std::lround(s.motion / gain)); },
               EventDataType(gain));
    return true;
}

Session *buildSession(Machine *mach, const Recording &rec)
{
    if (!mach || rec.samples.isEmpty()) {
        return nullptr;
    }
    const SessionID sid = SessionID(rec.start().toUTC().toSecsSinceEpoch());
    auto *session = new Session(mach, sid);
    session->really_set_first(rec.start().toMSecsSinceEpoch());

    addChannel(session, OXI_SPO2, rec.samples, [](const Sample &s) { return s.spo2 > 0 ? s.spo2 : -1; });
    addChannel(session, OXI_Pulse, rec.samples, [](const Sample &s) { return s.pulse > 0 ? s.pulse : -1; });
    const bool motion = addMotion(session, rec.samples);

    calcSPO2Drop(session);
    calcPulseChange(session);
    for (ChannelID code : { OXI_Pulse, OXI_SPO2, OXI_PulseChange, OXI_SPO2Drop }) {
        session->first(code);
        session->last(code);
        session->count(code);
    }
    for (ChannelID code : { OXI_PulseChange, OXI_SPO2Drop }) {
        session->cph(code);
        session->sph(code);
    }
    for (ChannelID code : { OXI_Pulse, OXI_SPO2 }) {
        session->Min(code);
        session->Max(code);
        session->avg(code);
        session->wavg(code);
    }
    if (motion) {
        // Session::Min() leaves out a list of all zeros, but a stretch without movement counts.
        for (EventList *list : session->eventlist.value(POS_Movement)) {
            session->updateMin(POS_Movement, list->Min());
        }
        session->first(POS_Movement);
        session->last(POS_Movement);
        session->count(POS_Movement);
        session->Min(POS_Movement);
        session->Max(POS_Movement);
        session->avg(POS_Movement);
        session->wavg(POS_Movement);
    }
    session->really_set_last(rec.end().toMSecsSinceEpoch());
    session->SetChanged(true);
    session->setOpened(true);
    return session;
}

} // namespace CsvOximetry
