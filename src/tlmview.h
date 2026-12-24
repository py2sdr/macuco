// Author: Edson Pereira (PY2SDR).
// TlmView -- the TLM tab: telemetry frames (dst TLM, ep4v2 docs/tlm-format.md),
// one sub-tab per sending station, as the QSO tab. Each sub-tab (TlmStation) is
// a table, one row per frame, above a pane with every field of the selected
// frame. Azimuth, elevation and distance are from the operator's grid when the
// frame arrived. Like the Monitor, the table and pane follow each new frame
// unless an older row is selected, and go back to the newest 5 minutes after
// the last selection.
#ifndef MACUCO_TLMVIEW_H
#define MACUCO_TLMVIEW_H

#include <QMap>
#include <QWidget>
#include <deque>
#include "decoderengine.h"
#include "tlm.h"

QT_BEGIN_NAMESPACE
class QTabWidget;
class QTableWidget;
class QTextBrowser;
class QSplitter;
class QTimer;
QT_END_NAMESPACE

// One station's telemetry: the table and the pane.
class TlmStation : public QWidget
{
public:
  explicit TlmStation(QWidget *parent = nullptr);

  void addFrame(const GuiFrame &f, const tlm::Info &t, const QString &myGrid);
  void zoom(int deltaPts);
  void recolor(bool dark);

private:
  struct Row
  {
    GuiFrame  f;
    tlm::Info t;
    QString   myGrid;
  };
  void           showDetail(); // on a selection change
  void           showRow(int row);
  static QString html(const Row &r);

  QTableWidget    *t_;
  QTextBrowser    *detail_;
  QSplitter       *split_;
  std::deque<Row>  rows_; // one per table row, same order
  QTimer          *followTimer_;
  QVector<double>  colW_; // column widths from the last zoom, unrounded
};

class TlmView : public QWidget
{
  Q_OBJECT
public:
  explicit TlmView(QWidget *parent = nullptr);

  // A decoded telemetry frame, into its sender's sub-tab (made on its first
  // frame; the current sub-tab does not change). `myGrid` is the operator's
  // locator (empty: no azimuth, elevation or distance).
  void addFrame(const GuiFrame &f, const tlm::Info &t, const QString &myGrid);
  void zoom(int deltaPts); // Ctrl +/-: every sub-tab, and the ones made later
  void recolor(bool dark); // the panes' text colors, on a theme change

private:
  QTabWidget                  *tabs_;
  QMap<QString, TlmStation *>  stations_; // by callsign, upper case
  int                          zoom_ = 0; // points added by Ctrl +/- so far
};

#endif // MACUCO_TLMVIEW_H
