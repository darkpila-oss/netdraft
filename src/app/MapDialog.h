// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Document.h"

#include <QDialog>

class QCheckBox;
class QLineEdit;
class QListWidget;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QGroupBox;
class QNetworkReply;

namespace netd {

// Page ▸ Map Background: turns the OpenStreetMap map of a page on or off,
// finds a place by name (Nominatim) or by coordinates, and sets scale and
// fading. The map server can be changed (any {z}/{x}/{y} tile server).
class MapDialog : public QDialog {
    Q_OBJECT
public:
    // `viewCentre`: scene point at the centre of the view, where a newly
    // chosen place goes.
    MapDialog(const MapBackground &map, const QPointF &viewCentre, QWidget *parent = nullptr);
    ~MapDialog() override;
    MapBackground result() const;

private:
    void search();
    void searchFinished(QNetworkReply *reply);
    void pickResult(int row);
    void setCoordinates(double lat, double lon);
    void restoreDefaults();
    void accept() override;

    MapBackground m_initial;
    QPointF m_viewCentre;
    double m_lat = 0, m_lon = 0;
    QString m_place;

    QCheckBox *m_enabled;
    QLineEdit *m_query;
    QPushButton *m_searchButton;
    QListWidget *m_results;
    QLabel *m_status;
    QLineEdit *m_coords;
    QSpinBox *m_zoom;
    QSlider *m_opacity;
    QGroupBox *m_server;
    QLineEdit *m_tileUrl, *m_attribution, *m_searchUrl;
    QNetworkReply *m_reply = nullptr;
};

} // namespace netd
