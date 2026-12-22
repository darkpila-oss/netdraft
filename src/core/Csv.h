// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace netd {

// Minimal RFC 4180 CSV: quoted fields, doubled quotes, newlines inside quotes.
// The separator is guessed from the header line (',', ';' or tab), so files
// saved by Excel with an Italian locale (';') read as well as plain ones.
struct CsvTable {
    QStringList header;
    QList<QStringList> rows;
    int column(const QStringList &names) const;   // first header matching any name, case-insensitive; -1
    QString value(int row, int column) const;
};

CsvTable parseCsv(const QString &text);
QChar guessSeparator(const QString &firstLine);
// One line per row, fields quoted when needed, rows ended by "\r\n".
QString writeCsv(const QList<QStringList> &rows, QChar sep = ',');

} // namespace netd
