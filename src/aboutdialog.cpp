// Author: Edson Pereira (PY2SDR).
#include "aboutdialog.h"
#include "theme.h"

#include <hamlib/rig.h>

#include <QDialogButtonBox>
#include <QFile>
#include <QKeySequence>
#include <QSettings>
#include <QShortcut>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

// The help text's size: points added to the default font, saved (help/zoom).
// Ctrl + and Ctrl - change it, Ctrl 0 goes back to the default.
static constexpr int kHelpZoomDefault = 2;
static constexpr int kHelpZoomMin = -4, kHelpZoomMax = 16;

// Zoom a page by `step` points: zoomIn() changes only the default font, so text
// with a size of its own (the Markdown importer's code blocks, in the system's
// fixed-width font) is moved by the same step.
static void zoomPage(QTextBrowser *b, int step)
{
  if (step == 0)
    return;
  b->zoomIn(step);
  struct Run
  {
    int    pos, len;
    double pt;
  };
  QVector<Run> runs;
  for (QTextBlock bl = b->document()->begin(); bl.isValid(); bl = bl.next())
    for (auto it = bl.begin(); !it.atEnd(); ++it)
    {
      const QTextFragment fr = it.fragment();
      if (fr.isValid() && fr.charFormat().hasProperty(QTextFormat::FontPointSize))
        runs.push_back({fr.position(), fr.length(), fr.charFormat().fontPointSize()});
    }
  QTextCursor c(b->document());
  for (const Run &r : std::as_const(runs))
  {
    c.setPosition(r.pos);
    c.setPosition(r.pos + r.len, QTextCursor::KeepAnchor);
    QTextCharFormat f;
    f.setFontPointSize(std::max(4.0, r.pt + step));
    c.mergeCharFormat(f);
  }
}

// A help file from the resources, with the version filled in.
static QString page(const QString &file, const QString &version)
{
  QFile f(":/help/" + file);
  if (!f.open(QIODevice::ReadOnly))
    return QString("Missing help page %1.").arg(file);
  // rig_version(): "Hamlib 4.7.2 <date> SHA=... 64-bit"; the second word is the version.
  const QString hamlib = QString::fromLatin1(rig_version()).section(' ', 1, 1);
  return QString::fromUtf8(f.readAll()).replace("%VERSION%", version).replace("%HAMLIB%", hamlib);
}

AboutDialog::AboutDialog(const QString &version, QWidget *parent) : QDialog(parent)
{
  setWindowTitle("About Macuco");
  auto                  *tabs = new QTabWidget;
  QList<QTextBrowser *> browsers;
  // The Trace and Changes tabs are docs/trace.md and CHANGES.md themselves,
  // shown as Markdown.
  for (const auto &[file, title] : {std::pair<QString, QString>{"about.html", "About"},
                                    {"window.html", "Window"},
                                    {"trace.md", "Trace"},
                                    {"changes.md", "Changes"}})
  {
    auto *b = new QTextBrowser;
    // Background and text from the palette (the theme); code and example blocks
    // a shade off the background. The window is built on each opening, so it
    // takes the theme of that moment.
    b->document()->setDefaultStyleSheet(QString("pre, code { background-color:%1; }"
                                                "h1 { font-size:x-large; } h2 { font-size:large; }")
                                            .arg(theme::dark() ? "#3a3a3a" : "#f0f0f0"));
    if (file.endsWith(".md"))
      b->setMarkdown(page(file, version));
    else
      b->setHtml(page(file, version));
    tabs->addTab(b, title);
    browsers << b;
  }
  // The text size, on every tab: the saved zoom, and Ctrl + / - / 0.
  const int zoom = QSettings().value("help/zoom", kHelpZoomDefault).toInt();
  for (QTextBrowser *b : std::as_const(browsers))
    zoomPage(b, zoom);
  auto setZoom = [browsers](int to) {
    QSettings  s;
    const int  from = s.value("help/zoom", kHelpZoomDefault).toInt();
    to              = std::clamp(to, kHelpZoomMin, kHelpZoomMax);
    for (QTextBrowser *b : browsers)
      zoomPage(b, to - from); // a step in points; negative zooms out
    s.setValue("help/zoom", to);
  };
  auto zoomBy = [setZoom](int step) { setZoom(QSettings().value("help/zoom", kHelpZoomDefault).toInt() + step); };
  for (const QKeySequence &k : {QKeySequence(Qt::CTRL | Qt::Key_Plus), QKeySequence(Qt::CTRL | Qt::Key_Equal)})
    connect(new QShortcut(k, this), &QShortcut::activated, this, [zoomBy] { zoomBy(1); });
  connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Minus), this), &QShortcut::activated, this,
          [zoomBy] { zoomBy(-1); });
  connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_0), this), &QShortcut::activated, this,
          [setZoom] { setZoom(kHelpZoomDefault); });
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

  auto *lay = new QVBoxLayout(this);
  lay->addWidget(tabs);
  lay->addWidget(buttons);
  resize(760, 640);
}
