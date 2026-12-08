// Copyright 2026 The Hermes Qt Spike Authors.

#include "src/gateway_http.h"

#include "src/stall_monitor.h"

#include "src/client_identity.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace hermes::ui {
namespace {

constexpr int kRequestTimeoutMs = 20000;

QUrl ScopedUrl(const GatewayEndpoint& endpoint, const QString& profile_name,
               const QString& path) {
  QUrl url(endpoint.api_origin + path);
  QUrlQuery query(url);
  query.addQueryItem(QStringLiteral("profile"), profile_name);
  url.setQuery(query);
  return url;
}

}  // namespace

// A request the transport thread owes a result for.
struct GatewayHttp::Job {
  std::mutex mutex;
  QSemaphore ready;
  bool delivered = false;
  bool cancelled = false;
  bool done = false;
  Result result;
  QNetworkReply* reply = nullptr;
  // Empty for the plain `Perform` case, which reports through `result`.
  std::function<void(const Result&)> deliver;
};

// What the transport thread owes one request. A `scoped_path` is resolved
// there, ticket and all, so a caller that cannot afford to block never mints.
struct GatewayHttp::Request {
  QByteArray method;
  QUrl url;
  QString ticket;
  // Non-empty: build the url from this route and mint the ticket on the
  // transport thread, overriding `url`/`ticket`.
  QString scoped_path;
  bool authenticate = true;
  QByteArray body;
  QByteArray content_type;
  bool parse_json = true;
  int transfer_timeout_ms = 0;
};

// The manager's own thread. Everything the reply needs (socket notifiers,
// timers, the reply's own event loop work) happens here, so the caller can
// park without pumping events of its own.
struct GatewayHttp::Transport {
  std::unique_ptr<QThread> thread;
  QObject* context = nullptr;
  QNetworkAccessManager* manager = nullptr;
};

GatewayHttp::GatewayHttp(QString home, QString profile_name,
                         GatewayEndpoint endpoint)
    : home_(std::move(home)),
      profile_name_(std::move(profile_name)),
      endpoint_(std::move(endpoint)) {}

GatewayEndpoint GatewayHttp::EndpointSnapshot() {
  std::lock_guard<std::mutex> lock(endpoint_mutex_);
  return endpoint_;
}

void GatewayHttp::SetEndpoint(const GatewayEndpoint& endpoint) {
  std::lock_guard<std::mutex> lock(endpoint_mutex_);
  endpoint_ = endpoint;
}

bool GatewayHttp::PumpEventsOnThisThread() {
  const QCoreApplication* app = QCoreApplication::instance();
  return app != nullptr && QThread::currentThread() == app->thread();
}

GatewayHttp::~GatewayHttp() {
  Abort();
  if (transport_ != nullptr) {
    Transport* transport = transport_.get();
    QMetaObject::invokeMethod(
        transport->context,
        [transport]() {
          delete transport->manager;
          transport->manager = nullptr;
        },
        Qt::BlockingQueuedConnection);
    transport->thread->quit();
    transport->thread->wait();
    delete transport->context;
    transport->context = nullptr;
  }
  delete manager_;
  manager_ = nullptr;
}

void GatewayHttp::EnsureTransport() {
  if (transport_ != nullptr) {
    return;
  }
  auto transport = std::make_unique<Transport>();
  transport->thread = std::make_unique<QThread>();
  transport->thread->setObjectName(QStringLiteral("hermes-http"));
  transport->context = new QObject();
  transport->context->moveToThread(transport->thread.get());
  transport->thread->start();
  Transport* raw = transport.get();
  QMetaObject::invokeMethod(
      raw->context,
      [raw]() {
        raw->manager = new QNetworkAccessManager();
        StallMonitor::Install(QStringLiteral("http"));
      },
      Qt::BlockingQueuedConnection);
  transport_ = std::move(transport);
}

bool GatewayHttp::MintTicket(QString* ticket, QString* error) {
  GatewayEndpoint endpoint = EndpointSnapshot();
  QString ticket_error;
  if (RequestTicket(home_, profile_name_, endpoint,
                    QStringLiteral("native-http"), ticket, &ticket_error)) {
    return true;
  }
  if (!endpoint.valid() || IsStaleEndpointError(ticket_error)) {
    GatewayEndpoint discovered;
    QString discover_error;
    if (!DiscoverEndpoint(&discovered, &discover_error)) {
      if (error != nullptr) {
        *error = ticket_error + QStringLiteral("; ") + discover_error;
      }
      return false;
    }
    SetEndpoint(discovered);
    if (!RequestTicket(home_, profile_name_, discovered,
                       QStringLiteral("native-http"), ticket, &ticket_error)) {
      if (error != nullptr) {
        *error = ticket_error;
      }
      return false;
    }
    return true;
  }
  if (error != nullptr) {
    *error = ticket_error;
  }
  return false;
}

void GatewayHttp::Abort() {
  // Anything already on its way back is stale from here on: the caller is
  // tearing down the state its answer would have updated.
  abort_epoch_->fetch_add(1);
  // abort() can deliver finished() synchronously, and those handlers drop the
  // reply from active_replies_, so walk a copy rather than the vector they
  // edit. A worker's requests live on the transport thread and are cancelled
  // instead, because their waiter is parked and cannot run its own abort.
  std::vector<QNetworkReply*> replies;
  std::vector<std::shared_ptr<Job>> jobs;
  {
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    replies = active_replies_;
    for (auto it = jobs_.begin(); it != jobs_.end();) {
      if (std::shared_ptr<Job> job = it->lock()) {
        jobs.push_back(std::move(job));
        ++it;
      } else {
        it = jobs_.erase(it);
      }
    }
  }
  for (QNetworkReply* reply : replies) {
    if (reply != nullptr) {
      reply->abort();
    }
  }
  for (const std::shared_ptr<Job>& job : jobs) {
    CancelJob(job);
  }
}

void GatewayHttp::ForgetJob(const std::shared_ptr<Job>& job) {
  std::lock_guard<std::mutex> lock(jobs_mutex_);
  std::erase_if(jobs_, [&job](const std::weak_ptr<Job>& entry) {
    const std::shared_ptr<Job> locked = entry.lock();
    return locked == nullptr || locked == job;
  });
}

void GatewayHttp::FinishJob(const std::shared_ptr<Job>& job,
                            const Result& result) {
  std::function<void(const Result&)> deliver;
  {
    std::lock_guard<std::mutex> lock(job->mutex);
    if (job->delivered) {
      return;
    }
    job->delivered = true;
    job->reply = nullptr;
    deliver = std::move(job->deliver);
    job->deliver = nullptr;
  }
  if (deliver) {
    deliver(result);
  } else {
    {
      std::lock_guard<std::mutex> lock(job->mutex);
      job->result = result;
      job->done = true;
    }
    job->ready.release();
  }
  ForgetJob(job);
}

void GatewayHttp::CancelJob(const std::shared_ptr<Job>& job) {
  {
    std::lock_guard<std::mutex> lock(job->mutex);
    if (job->delivered) {
      return;
    }
    job->cancelled = true;
  }
  QObject* context = transport_ == nullptr ? nullptr : transport_->context;
  if (context == nullptr) {
    return;
  }
  QMetaObject::invokeMethod(
      context,
      [job]() {
        QNetworkReply* reply = nullptr;
        {
          std::lock_guard<std::mutex> lock(job->mutex);
          reply = job->reply;
        }
        // A job whose start lambda has not run yet reports the cancellation
        // itself; one already on the wire has to be aborted to answer.
        if (reply != nullptr) {
          reply->abort();
        }
      },
      Qt::QueuedConnection);
}

std::shared_ptr<GatewayHttp::Job> GatewayHttp::StartOffThread(
    const Request& request, std::function<void(const Result&)> deliver) {
  EnsureTransport();
  auto job = std::make_shared<Job>();
  job->deliver = std::move(deliver);
  {
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    jobs_.push_back(job);
  }
  QNetworkAccessManager* manager = transport_->manager;
  QObject* context = transport_->context;
  QMetaObject::invokeMethod(
      context,
      [this, job, manager, request]() {
        bool cancelled = false;
        {
          std::lock_guard<std::mutex> lock(job->mutex);
          cancelled = job->cancelled;
        }
        if (cancelled) {
          Result result;
          result.error = QStringLiteral("gateway request canceled");
          FinishJob(job, result);
          return;
        }
        // Resolving the route here is what keeps a caller that cannot block
        // from blocking: the ticket is a control-socket round trip, and this
        // thread has nothing else to do with its wait.
        QUrl url = request.url;
        QString ticket = request.ticket;
        if (!request.scoped_path.isEmpty()) {
          QString ticket_error;
          if (request.authenticate &&
              !MintTicket(&ticket, &ticket_error)) {
            Result result;
            result.error = ticket_error;
            FinishJob(job, result);
            return;
          }
          url = ScopedUrl(EndpointSnapshot(), profile_name_,
                          request.scoped_path);
        }
        QNetworkReply* reply =
            Send(manager, request.method,
                 BuildRequest(url, ticket, request.body, request.content_type,
                              request.transfer_timeout_ms),
                 request.body);
        {
          std::lock_guard<std::mutex> lock(job->mutex);
          job->reply = reply;
        }
        QObject::connect(
            reply, &QNetworkReply::finished, reply,
            [this, job, reply, parse_json = request.parse_json]() {
              FinishJob(job, ReadReply(reply, parse_json));
            });
      },
      Qt::QueuedConnection);
  return job;
}

GatewayHttp::Result GatewayHttp::AwaitJob(const std::shared_ptr<Job>& job,
                                          int timeout_ms) {
  job->ready.tryAcquire(1, timeout_ms);
  Result result;
  {
    std::lock_guard<std::mutex> lock(job->mutex);
    if (job->done) {
      return job->result;
    }
  }
  // Nothing answered in time. Cancel so a late reply is dropped instead of
  // landing in a job this frame no longer owns.
  CancelJob(job);
  {
    std::lock_guard<std::mutex> lock(job->mutex);
    if (job->done) {
      return job->result;
    }
  }
  ForgetJob(job);
  result.error = QStringLiteral("gateway request timed out");
  return result;
}

QNetworkRequest GatewayHttp::BuildRequest(const QUrl& url,
                                          const QString& ticket,
                                          const QByteArray& body,
                                          const QByteArray& content_type,
                                          int transfer_timeout_ms) {
  QNetworkRequest request(url);
  // A caller that does not wait cannot time out on its own, so the transport
  // ends the transfer instead of leaving the reply open forever.
  if (transfer_timeout_ms > 0) {
    request.setTransferTimeout(transfer_timeout_ms);
  }
  request.setRawHeader("Accept", "application/json");
  // Names the client and the exact build behind every request, so the gateway's
  // logs can tell one native build from another.
  request.setRawHeader("User-Agent", ClientUserAgent().toUtf8());
  if (!ticket.isEmpty()) {
    request.setRawHeader("X-Hermes-Gateway-Ticket", ticket.toUtf8());
  }
  if (!content_type.isEmpty()) {
    request.setHeader(QNetworkRequest::ContentTypeHeader, content_type);
  } else if (!body.isEmpty()) {
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  }
  return request;
}

QNetworkReply* GatewayHttp::Send(QNetworkAccessManager* manager,
                                 const QByteArray& method,
                                 const QNetworkRequest& request,
                                 const QByteArray& body) {
  if (method == "GET") {
    return manager->get(request);
  }
  if (method == "PUT") {
    return manager->put(request, body);
  }
  if (method == "POST") {
    return manager->post(request, body);
  }
  return manager->sendCustomRequest(request, method, body);
}

GatewayHttp::Result GatewayHttp::Perform(const QByteArray& method,
                                         const QUrl& url, const QString& ticket,
                                         const QByteArray& body,
                                         const QByteArray& content_type,
                                         bool parse_json, int timeout_ms) {
  // Naming the request here covers every caller on every thread, so a stall
  // report points at the route that took the thread out of its loop.
  StallMonitor::Activity activity(
      QStringLiteral("%1 %2").arg(QString::fromLatin1(method), url.path()));
  const int timeout = timeout_ms > 0 ? timeout_ms : kRequestTimeoutMs;
  if (!PumpEventsOnThisThread()) {
    Request request;
    request.method = method;
    request.url = url;
    request.ticket = ticket;
    request.body = body;
    request.content_type = content_type;
    request.parse_json = parse_json;
    return AwaitJob(StartOffThread(request, nullptr), timeout);
  }

  Result result;
  if (manager_ == nullptr) {
    manager_ = new QNetworkAccessManager();
  }
  QNetworkReply* reply = Send(
      manager_, method, BuildRequest(url, ticket, body, content_type), body);
  {
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    active_replies_.push_back(reply);
  }
  QEventLoop loop;
  QTimer timeout_timer;
  QObject::connect(&timeout_timer, &QTimer::timeout, &loop, &QEventLoop::quit);
  QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
  timeout_timer.start(timeout);
  loop.exec();
  {
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    std::erase(active_replies_, reply);
  }

  if (!reply->isFinished()) {
    reply->abort();
    reply->deleteLater();
    result.error = QStringLiteral("gateway request timed out");
    return result;
  }

  return ReadReply(reply, parse_json);
}

void GatewayHttp::GetJsonBatch(const QStringList& paths,
                               const GetJsonCallback& on_result,
                               int timeout_ms) {
  if (paths.isEmpty() || !on_result) {
    return;
  }
  StallMonitor::Activity activity(
      QStringLiteral("batch of %1 (%2)").arg(paths.size()).arg(paths.value(0)));
  if (!PumpEventsOnThisThread()) {
    GetJsonBatchOffThread(paths, on_result, timeout_ms);
    return;
  }
  if (manager_ == nullptr) {
    manager_ = new QNetworkAccessManager();
  }
  struct Batch {
    QEventLoop loop;
    int remaining = 0;
    // Once this call returns, a late reply must not reach the caller's
    // callback: its locals (page state, captured vectors) are gone.
    bool stopped = false;
    std::vector<QNetworkReply*> replies;
  };
  auto batch = std::make_shared<Batch>();
  // Which paths already produced a result, so a timeout can still report the
  // ones that never answered: a page counts answers to know it is done.
  auto answered = std::make_shared<std::vector<bool>>(paths.size(), false);
  // Mutable so a 401 can re-issue the same path after minting a fresh ticket.
  auto start = std::make_shared<std::function<void(int, bool)>>();
  *start = [this, batch, answered, on_result, start, paths](int index,
                                                            bool retried) {
    QString ticket;
    QString ticket_error;
    if (!MintTicket(&ticket, &ticket_error)) {
      (*answered)[index] = true;
      on_result(index, false, QJsonDocument(), ticket_error);
      if (--batch->remaining <= 0) {
        batch->loop.quit();
      }
      return;
    }
    QNetworkRequest request(
        ScopedUrl(EndpointSnapshot(), profile_name_, paths.at(index)));
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("X-Hermes-Gateway-Ticket", ticket.toUtf8());
    QNetworkReply* reply = manager_->get(request);
    batch->replies.push_back(reply);
    {
      std::lock_guard<std::mutex> lock(jobs_mutex_);
      active_replies_.push_back(reply);
    }
    QObject::connect(
        reply, &QNetworkReply::finished, &batch->loop,
        [this, batch, answered, reply, index, retried, on_result, start]() {
          {
            std::lock_guard<std::mutex> lock(jobs_mutex_);
            std::erase(active_replies_, reply);
          }
          if (batch->stopped) {
            return;
          }
          const Result result = ReadReply(reply);
          // Tickets are single use: a 401 means this one was spent or the
          // gateway instance moved, so retry the path once with a fresh one.
          if (result.status == 401 && !retried) {
            (*start)(index, true);
            return;
          }
          (*answered)[index] = true;
          on_result(index, result.ok, result.document, result.error);
          if (--batch->remaining <= 0) {
            batch->loop.quit();
          }
        });
  };

  batch->remaining = static_cast<int>(paths.size());
  for (int i = 0; i < paths.size(); ++i) {
    (*start)(i, false);
  }
  QTimer timeout;
  timeout.setSingleShot(true);
  QObject::connect(&timeout, &QTimer::timeout, &batch->loop,
                   [batch]() { batch->loop.quit(); });
  timeout.start(timeout_ms > 0 ? timeout_ms : kRequestTimeoutMs);
  batch->loop.exec();

  // Anything still in flight timed out or was aborted at shutdown. Detach and
  // cancel it so its callback cannot run after this function returns.
  batch->stopped = true;
  for (QNetworkReply* reply : batch->replies) {
    // A reply leaves active_replies_ as soon as it finishes, and finishing also
    // schedules its deletion; touching it now would reach freed memory.
    bool in_flight = false;
    {
      std::lock_guard<std::mutex> lock(jobs_mutex_);
      in_flight = std::find(active_replies_.begin(), active_replies_.end(),
                            reply) != active_replies_.end();
      if (in_flight) {
        std::erase(active_replies_, reply);
      }
    }
    if (!in_flight) {
      continue;
    }
    QObject::disconnect(reply, nullptr, &batch->loop, nullptr);
    if (!reply->isFinished()) {
      reply->abort();
    }
    reply->deleteLater();
  }
  // Report the paths that never landed. Without this a timed-out page would
  // wait for an answer that is not coming and keep rendering "Loading…".
  for (int i = 0; i < static_cast<int>(answered->size()); ++i) {
    if (!(*answered)[i]) {
      (*answered)[i] = true;
      on_result(i, false, QJsonDocument(),
                QStringLiteral("gateway request timed out"));
    }
  }
  // The re-issuing lambda holds a reference to itself so a 401 can retry the
  // same path; drop it now that no reply can call back.
  *start = nullptr;
}

void GatewayHttp::GetJsonBatchOffThread(const QStringList& paths,
                                        const GetJsonCallback& on_result,
                                        int timeout_ms) {
  StallMonitor::Activity activity(
      QStringLiteral("batch of %1 (%2)").arg(paths.size()).arg(paths.value(0)));
  // Same contract as the UI-thread batch, but the transport thread only drops
  // answers into a queue: this thread reports them, so `on_result` never runs
  // on the network thread and the page keeps its own state single-threaded.
  struct Batch {
    std::mutex mutex;
    QSemaphore ready;
    std::deque<std::pair<int, Result>> landed;
    std::vector<bool> delivered;
  };
  auto batch = std::make_shared<Batch>();
  batch->delivered.assign(static_cast<std::size_t>(paths.size()), false);
  auto push = [batch](int index, const Result& result) {
    {
      std::lock_guard<std::mutex> lock(batch->mutex);
      const auto slot = static_cast<std::size_t>(index);
      if (batch->delivered[slot]) {
        return;
      }
      batch->delivered[slot] = true;
      batch->landed.emplace_back(index, result);
    }
    batch->ready.release();
  };
  auto retried = std::make_shared<std::vector<bool>>(paths.size(), false);
  auto jobs = std::make_shared<std::vector<std::shared_ptr<Job>>>();
  auto start = std::make_shared<std::function<void(int)>>();
  *start = [this, paths, jobs, push](int index) {
    // The transport thread mints the ticket, so a batch started here does not
    // spend this thread's time on the control socket.
    Request request;
    request.method = "GET";
    request.scoped_path = paths.at(index);
    jobs->push_back(StartOffThread(
        request, [push, index](const Result& result) { push(index, result); }));
  };
  for (int i = 0; i < static_cast<int>(paths.size()); ++i) {
    (*start)(i);
  }

  QElapsedTimer clock;
  clock.start();
  const int deadline = timeout_ms > 0 ? timeout_ms : kRequestTimeoutMs;
  int remaining = static_cast<int>(paths.size());
  while (remaining > 0) {
    const qint64 left = deadline - clock.elapsed();
    if (left <= 0 ||
        !batch->ready.tryAcquire(1, static_cast<int>(left))) {
      break;
    }
    int index = -1;
    Result result;
    {
      std::lock_guard<std::mutex> lock(batch->mutex);
      if (batch->landed.empty()) {
        continue;
      }
      index = batch->landed.front().first;
      result = batch->landed.front().second;
      batch->landed.pop_front();
    }
    // Tickets are single use: a 401 means this one was spent or the gateway
    // instance moved, so retry the path once with a fresh one.
    const auto slot = static_cast<std::size_t>(index);
    if (result.status == 401 && !(*retried)[slot]) {
      (*retried)[slot] = true;
      {
        std::lock_guard<std::mutex> lock(batch->mutex);
        batch->delivered[slot] = false;
      }
      (*start)(index);
      continue;
    }
    --remaining;
    on_result(index, result.ok, result.document, result.error);
  }

  // Anything still on the wire answers after this frame is gone.
  for (const std::shared_ptr<Job>& job : *jobs) {
    CancelJob(job);
  }
  // Report what landed past the deadline, then the paths that never answered:
  // a page counts answers to know it is done.
  for (;;) {
    int index = -1;
    Result result;
    {
      std::lock_guard<std::mutex> lock(batch->mutex);
      if (batch->landed.empty()) {
        break;
      }
      index = batch->landed.front().first;
      result = batch->landed.front().second;
      batch->landed.pop_front();
    }
    on_result(index, result.ok, result.document, result.error);
  }
  for (int i = 0; i < static_cast<int>(paths.size()); ++i) {
    bool delivered = false;
    {
      std::lock_guard<std::mutex> lock(batch->mutex);
      delivered = batch->delivered[static_cast<std::size_t>(i)];
    }
    if (delivered) {
      continue;
    }
    on_result(i, false, QJsonDocument(),
              QStringLiteral("gateway request timed out"));
  }
}

void GatewayHttp::GetJsonAsync(const QString& path, QObject* receiver,
                               ReplyCallback on_reply, bool authenticate,
                               int timeout_ms) {
  RequestJsonAsync("GET", path, QJsonObject(), receiver, std::move(on_reply),
                   authenticate, timeout_ms);
}

void GatewayHttp::RequestJsonAsync(const QByteArray& method,
                                   const QString& path, const QJsonObject& body,
                                   QObject* receiver, ReplyCallback on_reply,
                                   bool authenticate, int timeout_ms) {
  if (receiver == nullptr || !on_reply) {
    return;
  }
  BatchReplyCallback wrapped =
      [on_reply = std::move(on_reply)](int, const Reply& reply) {
        on_reply(reply);
      };
  StartAsync(method, path, body, receiver, wrapped, 0, authenticate, timeout_ms,
             false);
}

void GatewayHttp::GetJsonBatchAsync(const QStringList& paths, QObject* receiver,
                                    BatchReplyCallback on_reply,
                                    bool authenticate, int timeout_ms) {
  if (receiver == nullptr || !on_reply || paths.isEmpty()) {
    return;
  }
  for (int i = 0; i < static_cast<int>(paths.size()); ++i) {
    StartAsync("GET", paths.at(i), QJsonObject(), receiver, on_reply, i,
               authenticate, timeout_ms, false);
  }
}

void GatewayHttp::StartAsync(const QByteArray& method, const QString& path,
                             const QJsonObject& body, QObject* receiver,
                             const BatchReplyCallback& on_reply, int index,
                             bool authenticate, int timeout_ms, bool retried) {
  // Nothing here blocks: the route is resolved, and its single-use ticket
  // minted, on the transport thread. See `Request::scoped_path`.
  const QByteArray payload =
      body.isEmpty() ? QByteArray()
                     : QJsonDocument(body).toJson(QJsonDocument::Compact);
  const int timeout = timeout_ms > 0 ? timeout_ms : kRequestTimeoutMs;
  const std::shared_ptr<std::atomic<quint64>> epoch = abort_epoch_;
  const quint64 started_at = epoch->load();
  Request request;
  request.method = method;
  request.scoped_path = path;
  request.authenticate = authenticate;
  request.body = payload;
  request.transfer_timeout_ms = timeout;
  StartOffThread(
      request,
      [this, epoch, started_at, receiver, on_reply, index, retried, method,
       path, body, authenticate, timeout_ms](const Result& result) {
        if (epoch->load() != started_at) {
          return;
        }
        // Tickets are single use: a 401 means this one was spent or the
        // gateway instance moved, so the path is retried once with a fresh
        // one. The retry is posted rather than issued from this thread so it
        // queues behind whatever the caller already asked for.
        if (result.status == 401 && !retried) {
          QMetaObject::invokeMethod(
              receiver,
              [this, epoch, started_at, method, path, body, receiver,
               on_reply, index, authenticate, timeout_ms]() {
                if (epoch->load() != started_at) {
                  return;
                }
                StartAsync(method, path, body, receiver, on_reply, index,
                           authenticate, timeout_ms, true);
              },
              Qt::QueuedConnection);
          return;
        }
        Reply reply;
        reply.ok = result.ok;
        reply.status = result.status;
        reply.error = result.error;
        reply.document = result.document;
        QMetaObject::invokeMethod(
            receiver, [on_reply, index, reply]() { on_reply(index, reply); },
            Qt::QueuedConnection);
      });
}

GatewayHttp::Result GatewayHttp::ReadReply(QNetworkReply* reply,
                                            bool parse_json) {
  Result result;
  // A cancelled request is answered by aborting its reply. Reading an aborted
  // reply logs "device not open"; the cancellation is the result we want.
  if (reply->error() == QNetworkReply::OperationCanceledError) {
    reply->deleteLater();
    result.error = QStringLiteral("gateway request canceled");
    return result;
  }

  result.status =
      reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  QByteArray response;
  if (reply->isReadable()) {
    response = reply->readAll();
  }
  const QString network_error = reply->errorString();
  reply->deleteLater();

  if (result.status == 0) {
    result.error = network_error.isEmpty()
                       ? QStringLiteral("gateway request failed")
                       : network_error;
    return result;
  }
  if (result.status < 200 || result.status >= 300) {
    QString detail;
    const QJsonDocument failure = QJsonDocument::fromJson(response);
    if (failure.isObject()) {
      const QJsonObject object = failure.object();
      for (const QString& key :
           {QStringLiteral("detail"), QStringLiteral("error"),
            QStringLiteral("message")}) {
        const QJsonValue value = object.value(key);
        if (value.isString() && !value.toString().trimmed().isEmpty()) {
          detail = value.toString().trimmed();
          break;
        }
      }
    }
    result.error = detail.isEmpty()
                       ? QStringLiteral("gateway HTTP %1: %2")
                             .arg(result.status)
                             .arg(QString::fromUtf8(response.left(240)))
                       : QStringLiteral("gateway HTTP %1: %2")
                             .arg(result.status)
                             .arg(detail);
    return result;
  }

  result.data = response;
  if (!parse_json) {
    result.ok = true;
    return result;
  }

  // 204/205 and a few DELETE routes answer with no body; that is still a
  // successful mutation, so an empty payload is only a parse failure when
  // something was actually written.
  if (!response.trimmed().isEmpty()) {
    QJsonParseError parse_error;
    result.document = QJsonDocument::fromJson(response, &parse_error);
    if (parse_error.error != QJsonParseError::NoError) {
      result.error = QStringLiteral("gateway returned invalid JSON");
      return result;
    }
  }
  result.ok = true;
  return result;
}

bool GatewayHttp::PostFile(const QString& path, const QString& file_path,
                           QString* uploaded_path, QString* error) {
  return PostMultipart(path, file_path, QJsonObject(), uploaded_path, error);
}

bool GatewayHttp::PostMultipart(const QString& path, const QString& file_path,
                                const QJsonObject& fields,
                                QString* uploaded_path, QString* error) {
  constexpr qint64 kMaxUploadBytes = 64LL * 1024 * 1024;
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly)) {
    if (error != nullptr) {
      *error = QStringLiteral("cannot read %1").arg(file_path);
    }
    return false;
  }
  if (file.size() > kMaxUploadBytes) {
    if (error != nullptr) {
      *error = QStringLiteral("file is larger than 64 MiB");
    }
    return false;
  }
  const QByteArray data = file.readAll();
  file.close();

  const QByteArray boundary =
      "----HermesNative" +
      QByteArray::number(QDateTime::currentMSecsSinceEpoch());
  const QString name = QFileInfo(file_path).fileName();
  QByteArray body;
  for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
    const QString value = it.value().isBool()
                              ? (it.value().toBool() ? QStringLiteral("true")
                                                     : QStringLiteral("false"))
                              : it.value().toVariant().toString();
    body += "--" + boundary + "\r\n";
    body += "Content-Disposition: form-data; name=\"" + it.key().toUtf8() +
            "\"\r\n\r\n";
    body += value.toUtf8() + "\r\n";
  }
  body += "--" + boundary + "\r\n";
  body += "Content-Disposition: form-data; name=\"file\"; filename=\"" +
          name.toUtf8() + "\"\r\n";
  body += "Content-Type: application/octet-stream\r\n\r\n";
  body += data;
  body += "\r\n--" + boundary + "--\r\n";
  const QByteArray content_type = "multipart/form-data; boundary=" + boundary;

  Result last;
  for (int attempt = 0; attempt < 2; ++attempt) {
    QString ticket;
    if (!MintTicket(&ticket, error)) {
      return false;
    }
    last = Perform(
        "POST", ScopedUrl(EndpointSnapshot(), profile_name_, path), ticket,
        body, content_type);
    if (last.ok) {
      if (uploaded_path != nullptr) {
        *uploaded_path =
            last.document.object().value(QStringLiteral("path")).toString();
      }
      return true;
    }
    if (last.status != 401) {
      break;
    }
  }
  if (error != nullptr) {
    *error = last.error;
  }
  return false;
}

bool GatewayHttp::DownloadFile(const QString& path, const QString& local_path,
                               QString* error) {
  Result last;
  for (int attempt = 0; attempt < 2; ++attempt) {
    QString ticket;
    if (!MintTicket(&ticket, error)) {
      return false;
    }
    last = Perform(
        "GET", ScopedUrl(EndpointSnapshot(), profile_name_, path), ticket,
        QByteArray(), QByteArray(), false);
    if (last.ok) {
      QSaveFile file(local_path);
      if (!file.open(QIODevice::WriteOnly) || file.write(last.data) < 0 ||
          !file.commit()) {
        if (error != nullptr) {
          *error = QStringLiteral("cannot write %1").arg(local_path);
        }
        return false;
      }
      return true;
    }
    if (last.status != 401) {
      break;
    }
  }
  if (error != nullptr) {
    *error = last.error;
  }
  return false;
}

bool GatewayHttp::RequestJson(const QString& method, const QString& path,
                              const QJsonObject& body, QJsonDocument* document,
                              QString* error, bool authenticate,
                              int timeout_ms) {
  const QByteArray payload =
      body.isEmpty() && method == QLatin1String("GET")
          ? QByteArray()
          : QJsonDocument(body).toJson(QJsonDocument::Compact);
  const QByteArray verb = method.toUpper().toLatin1();

  const int attempts = authenticate ? 2 : 1;
  Result last;
  for (int attempt = 0; attempt < attempts; ++attempt) {
    QString ticket;
    if (authenticate && !MintTicket(&ticket, error)) {
      return false;
    }
    last = Perform(
        verb, ScopedUrl(EndpointSnapshot(), profile_name_, path), ticket,
        payload, QByteArray(), true, timeout_ms);
    if (last.ok) {
      if (document != nullptr) {
        *document = last.document;
      }
      return true;
    }
    // A ticket is one-use. A 401 on the first attempt means this one was
    // already spent or the instance moved; mint again once before failing.
    if (last.status != 401) {
      break;
    }
  }

  if (error != nullptr) {
    *error = last.error;
  }
  return false;
}

bool GatewayHttp::GetJson(const QString& path, QJsonDocument* document,
                          QString* error, bool authenticate, int timeout_ms) {
  return RequestJson(QStringLiteral("GET"), path, QJsonObject(), document,
                     error, authenticate, timeout_ms);
}

bool GatewayHttp::PutJson(const QString& path, const QJsonObject& body,
                          QJsonDocument* document, QString* error,
                          bool authenticate) {
  return RequestJson(QStringLiteral("PUT"), path, body, document, error,
                     authenticate);
}

bool GatewayHttp::PostJson(const QString& path, const QJsonObject& body,
                           QJsonDocument* document, QString* error,
                           bool authenticate) {
  return RequestJson(QStringLiteral("POST"), path, body, document, error,
                     authenticate);
}

bool GatewayHttp::PatchJson(const QString& path, const QJsonObject& body,
                            QJsonDocument* document, QString* error,
                            bool authenticate) {
  return RequestJson(QStringLiteral("PATCH"), path, body, document, error,
                     authenticate);
}

bool GatewayHttp::DeleteJson(const QString& path, const QJsonObject& body,
                             QJsonDocument* document, QString* error,
                             bool authenticate) {
  return RequestJson(QStringLiteral("DELETE"), path, body, document, error,
                     authenticate);
}

}  // namespace hermes::ui
