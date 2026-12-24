// Author: Edson Pereira (PY2SDR).
// AboutDialog -- what Macuco and EP4 are, how the window works, and what each
// Trace line means: three tabs of HTML compiled in from help/ (help.qrc). Opened
// by clicking the name under the tabs.
#ifndef MACUCO_ABOUTDIALOG_H
#define MACUCO_ABOUTDIALOG_H

#include <QDialog>

class AboutDialog : public QDialog
{
  Q_OBJECT
public:
  // `version` replaces %VERSION% in the pages.
  explicit AboutDialog(const QString &version, QWidget *parent = nullptr);
};

#endif // MACUCO_ABOUTDIALOG_H
