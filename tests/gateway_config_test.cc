// Copyright 2026 The Hermes Qt Spike Authors.

#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSemaphore>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>
#include <QtTest>

#include <atomic>
#include <memory>

#include "src/gateway_endpoint.h"
#include "src/gateway_http.h"

namespace {

QJsonValue FindKey(const QJsonObject& object, const QString& key) {
  const QStringList parts = key.split(QLatin1Char('.'));
  QJsonValue current = object;
  for (const QString& part : parts) {
    if (!current.isObject()) {
      return QJsonValue();
    }
    const QJsonObject row = current.toObject();
    if (!row.contains(part)) {
      return QJsonValue();
    }
    current = row.value(part);
  }
  return current;
}

// A gateway that takes its time: every request is answered with `payload` after
// `delay_ms`. A caller that waits has no choice but to sit there; a caller that
// does not wait should keep running its own loop in the meantime.
class SlowHttpServer : public QTcpServer {
 public:
  SlowHttpServer(QByteArray payload, int delay_ms)
      : payload_(std::move(payload)), delay_ms_(delay_ms) {}

 protected:
  void incomingConnection(qintptr handle) override {
    auto* socket = new QTcpSocket(this);
    if (!socket->setSocketDescriptor(handle)) {
      delete socket;
      return;
    }
    connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
      if (socket->property("answered").toBool()) {
        return;
      }
      if (!socket->readAll().contains("\r\n\r\n")) {
        return;
      }
      socket->setProperty("answered", true);
      QTimer::singleShot(delay_ms_, socket, [this, socket]() {
        QByteArray response = "HTTP/1.1 200 OK\r\n";
        response += "Content-Type: application/json\r\n";
        response += "Content-Length: " + QByteArray::number(payload_.size());
        response += "\r\nConnection: close\r\n\r\n";
        response += payload_;
        socket->write(response);
        socket->flush();
        socket->disconnectFromHost();
      });
    });
    connect(socket, &QTcpSocket::disconnected, socket,
            &QObject::deleteLater);
  }

 private:
  QByteArray payload_;
  int delay_ms_ = 0;
};

}  // namespace

// Live contract test: GET the sparse config, write the *same* scalar back with
// PUT /api/config, then read it again. This proves the native save path is
// accepted by the gateway without changing the user's settings.
class GatewayConfigTest : public QObject {
  Q_OBJECT

 private slots:
  void putConfigRoundTrips();
  void settingsPageEndpointsRespond();
  void settingsPagePayloadShapesMatchRenderers();
  void uiPreferencesPatchRoundTrips();
  void staleRuntimeErrorRequiresRediscovery();
  void staleInstanceRediscoveryRetriesRequest();
  void offLoopRequestDoesNotReenterQueuedSlots();
  void asyncRequestLeavesTheCallerFree();
  void asyncBatchReportsEveryIndex();
  void abortDropsAnswersAlreadyInFlight();
};

void GatewayConfigTest::staleRuntimeErrorRequiresRediscovery() {
  QVERIFY(hermes::ui::IsStaleEndpointError(
      QStringLiteral("PermissionError: stale runtime instance")));
  QVERIFY(hermes::ui::IsStaleEndpointError(
      QStringLiteral("Gateway bootstrap identity changed; retry launch")));
  QVERIFY(!hermes::ui::IsStaleEndpointError(
      QStringLiteral("gateway control socket not found")));
  QVERIFY(!hermes::ui::IsStaleEndpointError(QString()));
}

void GatewayConfigTest::staleInstanceRediscoveryRetriesRequest() {
  hermes::ui::GatewayEndpoint endpoint;
  QString error;
  if (!hermes::ui::DiscoverEndpoint(&endpoint, &error)) {
    QSKIP("gateway not running");
  }

  // Simulate the state left behind by a gateway restart: same control socket,
  // same API origin, old instance id. The request must rediscover the new
  // endpoint and retry instead of surfacing the stale-runtime failure.
  endpoint.instance_id = QStringLiteral("stale-instance-for-test");
  hermes::ui::GatewayHttp http(hermes::ui::HermesHome(),
                               QStringLiteral("default"), endpoint);
  QJsonDocument config;
  QVERIFY2(http.GetJson(QStringLiteral("/api/config?include_defaults=false"),
                        &config, &error),
           qUtf8Printable(error));
  QVERIFY(config.isObject());
}

void GatewayConfigTest::putConfigRoundTrips() {
  hermes::ui::GatewayEndpoint endpoint;
  QString error;
  if (!hermes::ui::DiscoverEndpoint(&endpoint, &error)) {
    QSKIP("gateway not running");
  }

  hermes::ui::GatewayHttp http(hermes::ui::HermesHome(),
                               QStringLiteral("default"), endpoint);
  QJsonDocument config_doc;
  QVERIFY2(http.GetJson(QStringLiteral("/api/config?include_defaults=false"),
                        &config_doc, &error),
           qUtf8Printable(error));
  const QJsonObject config = config_doc.object();

  const QString key = QStringLiteral("display.show_reasoning");
  const QJsonValue current = FindKey(config, key);
  if (!current.isBool()) {
    QSKIP("display.show_reasoning is not present in the sparse config");
  }

  const QJsonObject patch{
      {QStringLiteral("display"),
       QJsonObject{{QStringLiteral("show_reasoning"), current.toBool()}}}};
  QJsonDocument response;
  QVERIFY2(http.PutJson(QStringLiteral("/api/config"),
                        QJsonObject{{QStringLiteral("config"), patch}},
                        &response, &error),
           qUtf8Printable(error));

  QJsonDocument after_doc;
  QVERIFY2(http.GetJson(QStringLiteral("/api/config?include_defaults=false"),
                        &after_doc, &error),
           qUtf8Printable(error));
  QCOMPARE(FindKey(after_doc.object(), key).toBool(), current.toBool());
}

void GatewayConfigTest::settingsPageEndpointsRespond() {
  hermes::ui::GatewayEndpoint endpoint;
  QString error;
  if (!hermes::ui::DiscoverEndpoint(&endpoint, &error)) {
    QSKIP("gateway not running");
  }
  hermes::ui::GatewayHttp http(hermes::ui::HermesHome(),
                               QStringLiteral("default"), endpoint);

  // Every source the Settings data pages read. A page is only "ported" if the
  // route it renders from actually answers for this profile.
  const QStringList paths{
      QStringLiteral("/api/env"),
      QStringLiteral("/api/providers/custom-endpoints"),
      QStringLiteral("/api/credentials/pool"),
      QStringLiteral("/api/webapp-access/status"),
      QStringLiteral("/api/dashboard/plugins"),
      QStringLiteral("/api/portal"),
      QStringLiteral("/api/status"),
      QStringLiteral("/api/hermes/update/check"),
      QStringLiteral("/api/sessions/stats"),
      QStringLiteral("/api/cron/jobs"),
      QStringLiteral("/api/tools/toolsets"),
      QStringLiteral("/api/skills"),
      QStringLiteral("/api/mcp/servers"),
  };
  for (const QString& path : paths) {
    QJsonDocument document;
    QString route_error;
    QVERIFY2(http.GetJson(path, &document, &route_error),
             qUtf8Printable(path + QStringLiteral(": ") + route_error));
    QVERIFY2(!document.isNull(), qUtf8Printable(path));
  }
}

void GatewayConfigTest::uiPreferencesPatchRoundTrips() {
  // /api/ui-preferences is newer than some released gateways; the native
  // client keeps its own preferences in QSettings and only mirrors them here,
  // so a gateway without the route is a skip, not a failure.
  hermes::ui::GatewayEndpoint endpoint;
  QString error;
  if (!hermes::ui::DiscoverEndpoint(&endpoint, &error)) {
    QSKIP("gateway not running");
  }
  hermes::ui::GatewayHttp http(hermes::ui::HermesHome(),
                               QStringLiteral("default"), endpoint);

  QJsonDocument before;
  if (!http.GetJson(QStringLiteral("/api/ui-preferences"), &before, &error)) {
    QSKIP("gateway does not expose /api/ui-preferences");
  }
  const QJsonObject values =
      before.object().value(QStringLiteral("values")).toObject();
  const QJsonValue current = values.value(QStringLiteral("native.font_scale"));
  const QString value = current.isString() && !current.toString().isEmpty()
                            ? current.toString()
                            : QStringLiteral("1.00");

  QJsonDocument response;
  QVERIFY2(http.PatchJson(
               QStringLiteral("/api/ui-preferences"),
               QJsonObject{
                   {QStringLiteral("values"),
                    QJsonObject{{QStringLiteral("native.font_scale"), value}}}},
               &response, &error),
           qUtf8Printable(error));

  QJsonDocument after;
  QVERIFY2(http.GetJson(QStringLiteral("/api/ui-preferences"), &after, &error),
           qUtf8Printable(error));
  QCOMPARE(after.object()
               .value(QStringLiteral("values"))
               .toObject()
               .value(QStringLiteral("native.font_scale"))
               .toString(),
           value);
}

void GatewayConfigTest::settingsPagePayloadShapesMatchRenderers() {
  hermes::ui::GatewayEndpoint endpoint;
  QString error;
  if (!hermes::ui::DiscoverEndpoint(&endpoint, &error)) {
    QSKIP("gateway not running");
  }
  hermes::ui::GatewayHttp http(hermes::ui::HermesHome(),
                               QStringLiteral("default"), endpoint);
  auto get = [&http, &error](const QString& path) {
    QJsonDocument document;
    const bool ok = http.GetJson(path, &document, &error);
    if (!ok) {
      qWarning("%s: %s", qUtf8Printable(path), qUtf8Printable(error));
    }
    return document;
  };

  // Providers/keys read a map of env rows.
  const QJsonObject env = get(QStringLiteral("/api/env")).object();
  QVERIFY(!env.isEmpty());
  QVERIFY(
      env.constBegin().value().toObject().contains(QStringLiteral("is_set")));

  const QJsonObject endpoints =
      get(QStringLiteral("/api/providers/custom-endpoints")).object();
  QVERIFY(endpoints.contains(QStringLiteral("endpoints")));

  // Plugins, jobs, toolsets and skills render from bare arrays.
  QVERIFY(get(QStringLiteral("/api/dashboard/plugins")).isArray());
  QVERIFY(get(QStringLiteral("/api/cron/jobs")).isArray());
  QVERIFY(get(QStringLiteral("/api/tools/toolsets")).isArray());
  QVERIFY(get(QStringLiteral("/api/skills")).isArray());

  // MCP servers, credentials and web access are wrapped objects.
  QVERIFY(get(QStringLiteral("/api/mcp/servers"))
              .object()
              .value(QStringLiteral("servers"))
              .isArray());
  QVERIFY(get(QStringLiteral("/api/credentials/pool"))
              .object()
              .value(QStringLiteral("providers"))
              .isArray());
  QVERIFY(get(QStringLiteral("/api/webapp-access/status"))
              .object()
              .contains(QStringLiteral("enabled")));

  const QJsonObject stats = get(QStringLiteral("/api/sessions/stats")).object();
  QVERIFY(stats.contains(QStringLiteral("total")));
}

void GatewayConfigTest::offLoopRequestDoesNotReenterQueuedSlots() {
  hermes::ui::GatewayEndpoint endpoint;
  QString error;
  if (!hermes::ui::DiscoverEndpoint(&endpoint, &error)) {
    QSKIP("gateway not running");
  }

  // A worker thread that blocks on a request must stay blocked. Waiting in a
  // nested event loop there delivers the thread's own queued calls, and each of
  // those blocks in a loop of its own: a settings page polling two endpoints
  // used to walk the ProfileWorker's stack straight off the end.
  auto* thread = new QThread();
  auto* context = new QObject();
  context->moveToThread(thread);
  thread->start();

  auto http = std::make_shared<hermes::ui::GatewayHttp>(
      hermes::ui::HermesHome(), QStringLiteral("default"), endpoint);
  auto depth = std::make_shared<std::atomic<int>>(0);
  auto max_depth = std::make_shared<std::atomic<int>>(0);
  auto finished = std::make_shared<QSemaphore>();
  auto answered = std::make_shared<std::atomic<int>>(0);

  constexpr int kCalls = 3;
  for (int i = 0; i < kCalls; ++i) {
    QMetaObject::invokeMethod(
        context,
        [http, depth, max_depth, finished, answered]() {
          const int now = depth->fetch_add(1) + 1;
          if (now > max_depth->load()) {
            max_depth->store(now);
          }
          QJsonDocument document;
          QString request_error;
          if (http->GetJson(QStringLiteral("/api/status"), &document,
                            &request_error)) {
            answered->fetch_add(1);
          }
          depth->fetch_sub(1);
          finished->release();
        },
        Qt::QueuedConnection);
  }
  for (int i = 0; i < kCalls; ++i) {
    QVERIFY2(finished->tryAcquire(1, 20000), "request never came back");
  }

  QCOMPARE(max_depth->load(), 1);
  QCOMPARE(answered->load(), kCalls);

  QMetaObject::invokeMethod(context, []() {}, Qt::BlockingQueuedConnection);
  thread->quit();
  thread->wait();
  delete context;
  delete thread;
}

void GatewayConfigTest::asyncRequestLeavesTheCallerFree() {
  SlowHttpServer server(QByteArrayLiteral(R"({"version":"9.9.9"})"), 300);
  QVERIFY(server.listen(QHostAddress::LocalHost));
  hermes::ui::GatewayEndpoint endpoint;
  endpoint.api_origin = QStringLiteral("http://127.0.0.1:%1")
                            .arg(server.serverPort());
  endpoint.instance_id = QStringLiteral("test");
  hermes::ui::GatewayHttp http(hermes::ui::HermesHome(),
                               QStringLiteral("default"), endpoint);

  int replies = 0;
  int beats = 0;
  hermes::ui::GatewayHttp::Reply answer;
  QEventLoop loop;
  QTimer heartbeat;
  heartbeat.setInterval(20);
  connect(&heartbeat, &QTimer::timeout, &loop, [&beats]() { ++beats; });

  QElapsedTimer call;
  call.start();
  http.GetJsonAsync(
      QStringLiteral("/api/status"), this,
      [&](const hermes::ui::GatewayHttp::Reply& reply) {
        answer = reply;
        ++replies;
        loop.quit();
      },
      /*authenticate=*/false);
  const qint64 returned_after = call.elapsed();
  heartbeat.start();
  if (replies == 0) {
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    loop.exec();
  }
  heartbeat.stop();

  // The call itself returned at once, and the caller's own loop kept running
  // while the answer was outstanding: that is the whole point of the async
  // verbs, and it is what a profile thread needs to keep streaming.
  QVERIFY2(returned_after < 100, qPrintable(QString::number(returned_after)));
  QVERIFY2(beats >= 3, qPrintable(QString::number(beats)));
  QCOMPARE(replies, 1);
  QVERIFY(answer.ok);
  QCOMPARE(answer.document.object().value(QStringLiteral("version")).toString(),
           QStringLiteral("9.9.9"));
}

void GatewayConfigTest::asyncBatchReportsEveryIndex() {
  SlowHttpServer server(QByteArrayLiteral(R"({"ok":true})"), 40);
  QVERIFY(server.listen(QHostAddress::LocalHost));
  hermes::ui::GatewayEndpoint endpoint;
  endpoint.api_origin = QStringLiteral("http://127.0.0.1:%1")
                            .arg(server.serverPort());
  endpoint.instance_id = QStringLiteral("test");
  hermes::ui::GatewayHttp http(hermes::ui::HermesHome(),
                               QStringLiteral("default"), endpoint);

  const QStringList paths = {QStringLiteral("/api/a"), QStringLiteral("/api/b"),
                             QStringLiteral("/api/c")};
  QVector<int> seen;
  QEventLoop loop;
  http.GetJsonBatchAsync(
      paths, this,
      [&](int index, const hermes::ui::GatewayHttp::Reply& reply) {
        QVERIFY(reply.ok);
        seen.push_back(index);
        if (seen.size() == paths.size()) {
          loop.quit();
        }
      },
      /*authenticate=*/false);
  QTimer::singleShot(10000, &loop, &QEventLoop::quit);
  loop.exec();

  QCOMPARE(seen.size(), paths.size());
  std::sort(seen.begin(), seen.end());
  QCOMPARE(seen, (QVector<int>{0, 1, 2}));
}

void GatewayConfigTest::abortDropsAnswersAlreadyInFlight() {
  SlowHttpServer server(QByteArrayLiteral(R"({"ok":true})"), 200);
  QVERIFY(server.listen(QHostAddress::LocalHost));
  hermes::ui::GatewayEndpoint endpoint;
  endpoint.api_origin = QStringLiteral("http://127.0.0.1:%1")
                            .arg(server.serverPort());
  endpoint.instance_id = QStringLiteral("test");
  hermes::ui::GatewayHttp http(hermes::ui::HermesHome(),
                               QStringLiteral("default"), endpoint);

  int replies = 0;
  http.GetJsonAsync(
      QStringLiteral("/api/status"), this,
      [&replies](const hermes::ui::GatewayHttp::Reply&) { ++replies; },
      /*authenticate=*/false);
  http.Abort();
  QTest::qWait(600);

  // A worker that aborts is on its way to a new session or a new profile; the
  // answer it no longer wants must not land on the state it is rebuilding.
  QCOMPARE(replies, 0);
}

QTEST_MAIN(GatewayConfigTest)
#include "gateway_config_test.moc"
