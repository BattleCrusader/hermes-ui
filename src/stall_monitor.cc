// Copyright 2026 The Hermes Qt Spike Authors.

#include "src/stall_monitor.h"

#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <vector>


namespace hermes::ui {

namespace {

// Started by the first Install; every report is timed from here.
QElapsedTimer& SinceStart() {
  static QElapsedTimer timer;
  return timer;
}

constexpr const char kProbeEnv[] = "HERMES_UI_STALL_PROBE";

// One interval during which an Activity was open. The watchdog reports a gap in
// its own ticks, and the honest name for that gap is whichever interval
// overlapped it most: the activity that was open at the last tick before the
// block may well have finished a microsecond later, and blaming it is how a
// four-second wait gets called "load cached state" when it was the gateway.
struct Span {
  QString name;
  qint64 start_ms = 0;
  qint64 end_ms = 0;
  int id = 0;
};

// A finished activity stays in the list for a while: the wait it produced is
// reported by the tick *after* it returns, and a span that was already erased
// by then cannot be blamed for the gap it caused.
constexpr qint64 kSpanMemoryMs = 5000;

// Touched only by its own thread, which is also the only thread the watchdog
// runs on: while the thread is blocked, neither of them runs at all.
thread_local std::vector<Span> spans;

int next_span_id = 1;

QString BlameFor(qint64 from_ms, qint64 to_ms) {
  qint64 best_overlap = 0;
  QString best;
  for (const Span& span : spans) {
    const qint64 start = std::max(span.start_ms, from_ms);
    const qint64 end = span.end_ms == 0 ? to_ms : std::min(span.end_ms, to_ms);
    const qint64 overlap = end - start;
    if (overlap > best_overlap) {
      best_overlap = overlap;
      best = span.name;
    }
  }
  return best;
}

class Watchdog : public QObject {
 public:
  Watchdog(QString label, QObject* parent)
      : QObject(parent), label_(std::move(label)) {
    last_tick_ms_ = QDateTime::currentMSecsSinceEpoch();
    timer_ = new QTimer(this);
    timer_->setTimerType(Qt::PreciseTimer);
    connect(timer_, &QTimer::timeout, this, [this]() { OnTick(); });
    timer_->start(StallMonitor::kTickMs);
  }

 private:
  void OnTick() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 gap = now - last_tick_ms_;
    const qint64 from = last_tick_ms_;
    last_tick_ms_ = now;
    const qint64 blocked = gap - StallMonitor::kTickMs;
    if (blocked < StallMonitor::kReportMs) {
      return;
    }
    // Forget what can no longer overlap any future gap.
    spans.erase(std::remove_if(spans.begin(), spans.end(),
                               [now](const Span& span) {
                                 return span.end_ms != 0 &&
                                        span.end_ms < now - kSpanMemoryMs;
                               }),
                spans.end());
    const QString blame = BlameFor(from, now);
    // When the block started, relative to the probe: tells a startup storm
    // apart from a steady-state one.
    const qint64 at = from - StallMonitor::StartedAtMs();
    if (blame.isEmpty()) {
      qInfo("stall thread=%s at=%lldms blocked_ms=%lld", qUtf8Printable(label_),
            static_cast<long long>(at), static_cast<long long>(blocked));
    } else {
      qInfo("stall thread=%s at=%lldms blocked_ms=%lld doing=%s",
            qUtf8Printable(label_), static_cast<long long>(at),
            static_cast<long long>(blocked), qUtf8Printable(blame));
    }
  }

  QString label_;
  QTimer* timer_ = nullptr;
  qint64 last_tick_ms_ = 0;
};
}  // namespace

bool StallMonitor::Enabled() {
  static const bool enabled = qEnvironmentVariableIsSet(kProbeEnv);
  return enabled;
}

StallMonitor::Activity::Activity(const QString& name) {
  if (!Enabled()) {
    return;
  }
  id_ = next_span_id++;
  spans.push_back(Span{name, QDateTime::currentMSecsSinceEpoch(), 0, id_});
}

StallMonitor::Activity::~Activity() { End(); }

void StallMonitor::Activity::End() {
  if (id_ == 0) {
    return;
  }
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  // Spans outlive their own scope, so they are found by id rather than by
  // position: a nested activity may already have closed above this one.
  for (Span& span : spans) {
    if (span.id == id_ && span.end_ms == 0) {
      span.end_ms = now;
      break;
    }
  }
  id_ = 0;
}

qint64 StallMonitor::StartedAtMs() {
  QElapsedTimer& timer = SinceStart();
  return timer.isValid() ? QDateTime::currentMSecsSinceEpoch() - timer.elapsed()
                         : 0;
}

void StallMonitor::Install(const QString& label) {
  if (!SinceStart().isValid()) {
    SinceStart().start();
  }
  if (!Enabled()) {
    return;
  }
  // One per thread, owned by that thread: a QObject may not be parented to
  // anything on another thread, and a process-lifetime diagnostic is exactly
  // what thread_local is for.
  static thread_local std::unique_ptr<Watchdog> watchdog;
  if (watchdog != nullptr) {
    return;
  }
  watchdog = std::make_unique<Watchdog>(label, nullptr);
}

}  // namespace hermes::ui
