// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_DIGEST_H_
#define HERMES_UI_DIGEST_H_

#include <QByteArray>
#include <QByteArrayView>
#include <QCryptographicHash>
#include <memory>

namespace hermes::ui {

// Hashes with one QCryptographicHash per thread instead of one per call.
//
// Every fresh QCryptographicHash fetches an OpenSSL EVP method and those
// blocks are never released again: measuring 2000 constructions retained ~9 KB
// each (30 x 224 B, 30 x 48 B, 28 x 16 B, plus a little more), and the app
// hashes a cache key on every cache write and a page fingerprint on every
// settings refresh. Over a day of use that was 1.6 GB of retained blocks for
// no benefit whatsoever.
//
// A reused instance costs nothing after its first call and returns the same
// digest bytes, so cache file names and fingerprints do not change. Callers
// must not hash recursively on one thread; nothing here does.
inline QByteArray Digest(QByteArrayView data,
                         QCryptographicHash::Algorithm algorithm) {
  struct Hasher {
    QCryptographicHash::Algorithm algorithm = QCryptographicHash::Sha256;
    std::unique_ptr<QCryptographicHash> instance;
  };
  thread_local Hasher hasher;
  if (!hasher.instance || hasher.algorithm != algorithm) {
    hasher.algorithm = algorithm;
    hasher.instance = std::make_unique<QCryptographicHash>(algorithm);
  }
  hasher.instance->reset();
  hasher.instance->addData(data);
  return hasher.instance->result();
}

}  // namespace hermes::ui

#endif  // HERMES_UI_DIGEST_H_
