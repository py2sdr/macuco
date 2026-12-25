// Author: Edson Pereira (PY2SDR).
#include "stdinsource.h"

#include <cstdio>
#include <cstring>

#include "diaglog.h"

StdinSource::StdinSource(QObject *parent) : AudioSource(parent) {}
StdinSource::~StdinSource() { stop(); }

void StdinSource::start()
{
  if (diag::on())
    diag::line("audio: stdin, float32 mono 8000 Hz, as fast as it is read (lag negative)");
  stop_ = false;
  th_   = std::thread([this] { run(); });
}

void StdinSource::stop()
{
  stop_ = true;
  if (th_.joinable())
    th_.join();
}

void StdinSource::run()
{
  float  buf[4096];
  size_t n;
  while (!stop_ && (n = fread(buf, sizeof(float), 4096, stdin)) > 0)
  {
    QVector<float> chunk((int)n);
    std::memcpy(chunk.data(), buf, n * sizeof(float));
    emit samples(chunk);
  }
  emit ended();
}
