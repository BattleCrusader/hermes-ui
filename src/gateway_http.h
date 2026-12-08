// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_GATEWAY_HTTP_H_
#define HERMES_UI_GATEWAY_HTTP_H_

#include <QJsonDocument>
#include <QJsonObject>
#include <QSemaphore>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "src/gateway_endpoint.h"

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;
class QThread;

namespace hermes::ui {

// Synchronous-looking JSON client for a profile worker.
//
// The UI thread waits in a nested event loop, which keeps the window painting
// during a slow request. Every other thread must not: a nested loop there
// delivers that thread's queued slot calls, each of which blocks in a loop of
// its own, and a page that fires several requests piles those frames up until
// the thread's stack runs out (the profile worker died that way the moment a
// settings page polled). Off the UI thread this client therefore runs the
// manager on its own transport thread and parks on a semaphore, so a waiting
// caller never re-enters itself.
class GatewayHttp {
 public:
  GatewayHttp(QString home, QString profile_name, GatewayEndpoint endpoint);
  ~GatewayHttp();

  GatewayHttp(const GatewayHttp&) = delete;
  GatewayHttp& operator=(const GatewayHttp&) = delete;

  // GET/PUT cover the config and session read/write paths.
  bool GetJson(const QString& path, QJsonDocument* document, QString* error,
               bool authenticate = true, int timeout_ms = 0);

  // Fires every GET at once on one ticket and reports each reply as it lands
  // (`index` addresses `paths`). A page with three routes then renders after
  // its fastest source instead of its slowest one. The callback runs on the
  // caller's thread inside this call's event loop, so it must not block.
  using GetJsonCallback = std::function<void(
      int index, bool ok, const QJsonDocument& document, const QString& error)>;
  void GetJsonBatch(const QStringList& paths, const GetJsonCallback& on_result,
                    int timeout_ms = 0);
  bool PutJson(const QString& path, const QJsonObject& body,
               QJsonDocument* document, QString* error,
               bool authenticate = true);

  // Every other REST verb the desktop uses. `body` is optional for DELETE,
  // which some gateway routes read as a JSON body (DELETE /api/env).
  bool PostJson(const QString& path, const QJsonObject& body,
                QJsonDocument* document, QString* error,
                bool authenticate = true);
  bool PatchJson(const QString& path, const QJsonObject& body,
                 QJsonDocument* document, QString* error,
                 bool authenticate = true);
  bool DeleteJson(const QString& path, const QJsonObject& body,
                  QJsonDocument* document, QString* error,
                  bool authenticate = true);

  // Multipart upload for the chat attachment routes. `uploaded_path` receives
  // the gateway-visible file path the prompt should reference.
  bool PostFile(const QString& path, const QString& file_path,
                QString* uploaded_path, QString* error);
  // Multipart upload with extra non-file form fields (the managed-file
  // upload-stream route needs a target `path`).
  bool PostMultipart(const QString& path, const QString& file_path,
                     const QJsonObject& fields, QString* uploaded_path,
                     QString* error);
  // Streams a workspace file to `local_path`, replacing it atomically.
  bool DownloadFile(const QString& path, const QString& local_path,
                    QString* error);

  // Generic escape hatch: `method` is an HTTP verb ("PUT", "PATCH", ...).
  // Returns false and fills *error for a non-2xx status or a transport error.
  bool RequestJson(const QString& method, const QString& path,
                   const QJsonObject& body, QJsonDocument* document,
                   QString* error, bool authenticate = true,
                   int timeout_ms = 0);

  // One answer, delivered on the thread that asked for it.
  struct Reply {
    bool ok = false;
    int status = 0;
    QString error;
    QJsonDocument document;
  };
  using ReplyCallback = std::function<void(const Reply&)>;
  // Per-reply progress for a batch. `index` addresses the path, so a page can
  // paint each source as it lands instead of waiting for the slowest one.
  using BatchReplyCallback = std::function<void(int index, const Reply&)>;

  // The non-blocking form of the verbs above: the manager stays on the
  // transport thread and the answer is posted to `receiver`'s event loop, so
  // the calling thread never leaves its own loop. That is the difference that
  // matters on a profile thread, which owes its socket and its transcript
  // every 50 ms, and on the UI thread, which owes the window a frame.
  //
  // `receiver` must outlive the answer. Qt drops a queued call whose receiver
  // is gone, so a closed window is safe; Abort() drops the answers that were
  // already in flight.
  void GetJsonAsync(const QString& path, QObject* receiver,
                    ReplyCallback on_reply, bool authenticate = true,
                    int timeout_ms = 0);
  void RequestJsonAsync(const QByteArray& method, const QString& path,
                        const QJsonObject& body, QObject* receiver,
                        ReplyCallback on_reply, bool authenticate = true,
                        int timeout_ms = 0);
  void GetJsonBatchAsync(const QStringList& paths, QObject* receiver,
                         BatchReplyCallback on_reply, bool authenticate = true,
                         int timeout_ms = 0);

  // Aborts every in-flight request. Safe from another thread: a caller parked
  // on a request cannot service its own abort.
  void Abort();

 private:
  struct Result {
    bool ok = false;
    int status = 0;
    QString error;
    QJsonDocument document;
    QByteArray data;
  };

  // One request handled by the transport thread. `deliver` runs on the
  // transport thread exactly once, unless the caller abandons the job first.
  struct Job;
  struct Request;
  struct Transport;

  // Off-thread path: post the request to the transport thread and wait.
  std::shared_ptr<Job> StartOffThread(
      const Request& request, std::function<void(const Result&)> deliver);
  void StartAsync(const QByteArray& method, const QString& path,
                  const QJsonObject& body, QObject* receiver,
                  const BatchReplyCallback& on_reply, int index,
                  bool authenticate, int timeout_ms, bool retried);
  Result AwaitJob(const std::shared_ptr<Job>& job, int timeout_ms);
  void FinishJob(const std::shared_ptr<Job>& job, const Result& result);
  void CancelJob(const std::shared_ptr<Job>& job);
  void ForgetJob(const std::shared_ptr<Job>& job);
  void EnsureTransport();
  void GetJsonBatchOffThread(const QStringList& paths,
                             const GetJsonCallback& on_result,
                             int timeout_ms);

  // Only the thread that owns the Qt event loop may wait in a nested loop. On
  // any other thread a nested loop is a stall that re-enters the caller.
  static bool PumpEventsOnThisThread();
  static QNetworkRequest BuildRequest(const QUrl& url, const QString& ticket,
                                      const QByteArray& body,
                                      const QByteArray& content_type,
                                      int transfer_timeout_ms = 0);
  static QNetworkReply* Send(QNetworkAccessManager* manager,
                             const QByteArray& method,
                             const QNetworkRequest& request,
                             const QByteArray& body);

  // The endpoint a request is built from. Snapshot under the lock: a mint on a
  // transport thread may replace it after a stale-instance failure.
  GatewayEndpoint EndpointSnapshot();
  void SetEndpoint(const GatewayEndpoint& endpoint);

  Result Perform(const QByteArray& method, const QUrl& url,
                 const QString& ticket, const QByteArray& body,
                 const QByteArray& content_type = QByteArray(),
                 bool parse_json = true, int timeout_ms = 0);
  // Turns a finished reply into a Result. Shared by the single-request and
  // batch paths so both report status codes and errors identically.
  static Result ReadReply(QNetworkReply* reply, bool parse_json = true);

  // Mints a native-http ticket. A gateway restart replaces the endpoint's
  // instance id while keeping its API origin, so retry once after discovering
  // the replacement instead of failing every request until the app restarts.
  bool MintTicket(QString* ticket, QString* error);

  QString home_;
  QString profile_name_;
  GatewayEndpoint endpoint_;
  // Created on first use by the thread that owns the Qt event loop, which is
  // the only thread allowed to wait for a reply in a nested loop.
  QNetworkAccessManager* manager_ = nullptr;
  // Every reply still in flight. A batch has several, so abort has to walk the
  // list instead of dropping one pointer.
  std::vector<QNetworkReply*> active_replies_;
  // Off-thread transport, created on the first request that needs it.
  std::unique_ptr<Transport> transport_;
  // Jobs the transport thread still owes a result for. Guards `jobs_mutex_`
  // and `active_replies_`, both of which Abort may touch from any thread.
  std::mutex jobs_mutex_;
  // A mint may rediscover the endpoint from a transport thread, so the origin
  // every request is built from is read through this lock.
  std::mutex endpoint_mutex_;
  std::vector<std::weak_ptr<Job>> jobs_;
  // Bumped by Abort. An async answer posted before the bump is not delivered:
  // the caller's state it was going to touch is on its way out.
  std::shared_ptr<std::atomic<quint64>> abort_epoch_ =
      std::make_shared<std::atomic<quint64>>(0);
};

}  // namespace hermes::ui

#endif  // HERMES_UI_GATEWAY_HTTP_H_
