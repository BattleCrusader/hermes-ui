// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_STALL_MONITOR_H_
#define HERMES_UI_STALL_MONITOR_H_

#include <QString>

namespace hermes::ui {

// Reports the turns a thread's event loop could not keep.
//
// A QTimer can only fire while its thread is idle, so the gap between two
// ticks is exactly the time that thread spent blocked. That makes this the
// honest measure of "is this thread doing its job": a profile thread that
// blocks in a gateway request stops reading its socket, and the transcript
// freezes for as long as its stall lasts.
//
// Armed only by HERMES_UI_STALL_PROBE=1. A 50 ms wake-up on every profile
// thread is a real cost, and this is a diagnostic, not a heartbeat.
class StallMonitor {
 public:
  static constexpr int kTickMs = 50;
  // One tick late is scheduling noise; two is work that belongs somewhere
  // else.
  static constexpr qint64 kReportMs = 100;

  // True when probing is on. Cheap enough to guard expensive labels.
  static bool Enabled();

  // Installs a monitor for the calling thread. Call it on the thread to watch,
  // once, after that thread's event loop is running.
  static void Install(const QString& label);
  // Wall-clock origin of the process's probe, so reports can say when a block
  // started rather than only how long it lasted.
  static qint64 StartedAtMs();

  // Names the work the calling thread is about to block on, so a report says
  // which operation stopped the loop instead of only how long it stopped. The
  // interval is recorded with its timestamps: a report blames the scope that
  // overlapped the stall, not whatever happened to be open at the last tick.
  class Activity {
   public:
    explicit Activity(const QString& name);
    ~Activity();
    // Closes the span early, for a scope that ends before the object does.
    void End();
    Activity(const Activity&) = delete;
    Activity& operator=(const Activity&) = delete;

   private:
    int id_ = 0;
  };
};

}  // namespace hermes::ui

#endif  // HERMES_UI_STALL_MONITOR_H_
