// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_BACKGROUND_TASK_H_
#define HERMES_UI_BACKGROUND_TASK_H_

#include <QFutureWatcher>
#include <QJsonObject>
#include <QObject>
#include <QtConcurrent/QtConcurrentRun>
#include <functional>
#include <utility>

namespace hermes::ui {

// Result envelope for work that touches the gateway or filesystem. Keeping the
// error beside the payload lets page code stay on the UI thread while all I/O
// happens on the global thread pool.
struct BackgroundResult {
  QJsonObject data;
  QString error;

  bool ok() const { return error.isEmpty(); }
};

using BackgroundDone = std::function<void(const BackgroundResult&)>;

// Runs `work` on the global thread pool, then invokes `done` on the thread that
// owns `context`. The watcher is parented to `context`, so a window close drops
// the completion instead of calling into a destroyed page.
void RunBackground(QObject* context, std::function<BackgroundResult()> work,
                   BackgroundDone done);

// The same contract for work whose answer is not a JSON object: a cache file
// load, for instance, hands back a struct. `done` runs on the thread that owns
// `context`, and is dropped entirely if that thread tears the context down
// first, which is what a closing window and a retiring worker both want.
template <typename T>
void RunBackgroundTask(QObject* context, std::function<T()> work,
                       std::function<void(T)> done) {
  if (context == nullptr || !work) {
    return;
  }
  auto* watcher = new QFutureWatcher<T>(context);
  QObject::connect(watcher, &QFutureWatcher<T>::finished, context,
                   [watcher, done = std::move(done)]() mutable {
                     T result = watcher->result();
                     watcher->deleteLater();
                     if (done) {
                       done(std::move(result));
                     }
                   });
  watcher->setFuture(QtConcurrent::run(std::move(work)));
}

}  // namespace hermes::ui

#endif  // HERMES_UI_BACKGROUND_TASK_H_
