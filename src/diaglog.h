// Author: Edson Pereira (PY2SDR).
// diag -- the diagnostic log (--diag): plain text lines, each beginning with
// the UTC time to the millisecond, written as they happen (flushed, so a log
// survives a crash or a kill). For finding out where the time goes on a slow
// computer: the decoder's lag behind the audio, slow feed() calls, every sync
// candidate rejected, every frame and burst, the GUI event loop's delay and the
// process's CPU use (DecoderEngine, MainWindow). Any thread may write.
#ifndef MACUCO_DIAGLOG_H
#define MACUCO_DIAGLOG_H

#include <QString>

namespace diag
{
// Start the log in ~/.local/share/macuco/diag/diag-YYYYMMDD-HHMMSS.log (UTC),
// with a first line describing the program, the build and the computer. False
// (and why in *err) when the file cannot be created.
bool    open(QString *err);
bool    on();      // the log is open; nothing is measured otherwise
QString path();
void    line(const QString &text);
double  cpuSeconds(); // the process's CPU time, user + system; -1 where not available
} // namespace diag

#endif // MACUCO_DIAGLOG_H
