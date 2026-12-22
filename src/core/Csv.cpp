// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Csv.h"

namespace netd {

QChar guessSeparator(const QString &firstLine)
{
    int best = 0;
    QChar sep = ',';
    for (QChar c : {QChar(','), QChar(';'), QChar('\t')}) {
        const int n = int(firstLine.count(c));
        if (n > best) {
            best = n;
            sep = c;
        }
    }
    return sep;
}

CsvTable parseCsv(const QString &input)
{
    QString text = input;
    if (text.startsWith(QChar(0xfeff)))
        text.remove(0, 1);
    const QChar sep = guessSeparator(text.section('\n', 0, 0));
    QList<QStringList> rows;
    QStringList row;
    QString field;
    bool quoted = false, any = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') {
                    field += '"';
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                field += c;
            }
            continue;
        }
        if (c == '"') {
            quoted = true;
            any = true;
        } else if (c == sep) {
            row << field;
            field.clear();
            any = true;
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
                ++i;
            if (any || !field.isEmpty()) {
                row << field;
                rows << row;
            }
            row.clear();
            field.clear();
            any = false;
        } else {
            field += c;
            any = true;
        }
    }
    if (any || !field.isEmpty()) {
        row << field;
        rows << row;
    }
    CsvTable t;
    if (!rows.isEmpty()) {
        t.header = rows.takeFirst();
        for (QString &h : t.header)
            h = h.trimmed();
    }
    t.rows = rows;
    return t;
}

int CsvTable::column(const QStringList &names) const
{
    for (const QString &n : names)
        for (int i = 0; i < header.size(); ++i)
            if (header[i].compare(n, Qt::CaseInsensitive) == 0)
                return i;
    return -1;
}

QString CsvTable::value(int row, int col) const
{
    if (col < 0 || row < 0 || row >= rows.size())
        return {};
    return rows[row].value(col).trimmed();
}

QString writeCsv(const QList<QStringList> &rows, QChar sep)
{
    QString out;
    for (const QStringList &r : rows) {
        QStringList cells;
        for (QString f : r) {
            // Spreadsheets run cells that start like a formula (=, +, -, @): a
            // label from someone else's drawing must stay text. Plain negative
            // numbers are left alone.
            // Spaces before the formula do not stop every program.
            if (const QString t = f.trimmed(); !t.isEmpty()) {
                const QChar c = t.front(), first = f.front();
                bool number = false;
                if (c == '-') t.toDouble(&number);
                if (c == '=' || c == '+' || c == '@' || first == '\t' || first == '\r' || (c == '-' && t.size() > 1 && !number)
                    || QStringLiteral("\uFF1D\uFF0B\uFF0D\uFF20").contains(c))   // the same signs, full width
                    f.prepend('\'');
            }
            if (f.contains(sep) || f.contains('"') || f.contains('\n') || f.contains('\r')) {
                f.replace('"', QStringLiteral("\"\""));
                f = '"' + f + '"';
            }
            cells << f;
        }
        out += cells.join(sep) + QStringLiteral("\r\n");
    }
    return out;
}

} // namespace netd
