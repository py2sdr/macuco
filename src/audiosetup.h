// Author: Edson Pereira (PY2SDR).
// The audio input and output chosen in the Config window, from the settings:
//   audio/input        "device" (a sound card) or "udp" (UDP audio, 48 kHz 16-bit)
//   audio/inputDevice  the input's name; empty: the system default
//   audio/udpPort      the UDP port, 7355 by default
//   audio/outputDevice the output's name; empty: the system default
// A device that is no longer present falls back to the system default, with a
// note on the terminal. The command-line options --stdin, --device and
// --tx-file take precedence (main.cpp).
#ifndef MACUCO_AUDIOSETUP_H
#define MACUCO_AUDIOSETUP_H

#include <QAudioDevice>
#include <QString>

class AudioSink;
class AudioSource;

namespace audiosetup
{
constexpr int kDefaultUdpPort = 7355;

QAudioDevice findInput(const QString &name);  // by name; the default if empty or absent
QAudioDevice findOutput(const QString &name); // the same for outputs
AudioSource *makeSource();                    // nullptr: no input device
AudioSink   *makeSink();                      // nullptr: no output device
} // namespace audiosetup

#endif // MACUCO_AUDIOSETUP_H
