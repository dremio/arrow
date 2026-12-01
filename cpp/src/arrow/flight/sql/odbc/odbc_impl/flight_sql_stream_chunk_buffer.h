// Licensed to the Apache Software Foundation (ASF) under one
// or more contributor license agreements.  See the NOTICE file
// distributed with this work for additional information
// regarding copyright ownership.  The ASF licenses this file
// to you under the Apache License, Version 2.0 (the
// "License"); you may not use this file except in compliance
// with the License.  You may obtain a copy of the License at
//
//   http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing,
// software distributed under the License is distributed on an
// "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
// KIND, either express or implied.  See the License for the
// specific language governing permissions and limitations
// under the License.

#pragma once

#include <atomic>
#include <mutex>
#include <vector>

#include "arrow/flight/client.h"
#include "arrow/flight/sql/client.h"
#include "arrow/flight/sql/odbc/odbc_impl/blocking_queue.h"

namespace arrow::flight::sql::odbc {

class FlightStreamChunkBuffer {
  BlockingQueue<
      std::pair<arrow::Result<FlightStreamChunk>, std::shared_ptr<FlightSqlClient>>>
      queue_;

  // Keep each endpoint’s DoGet stream reader so Cancel() can interrupt a producer
  // blocked in Next() while waiting for the network.
  std::mutex readers_mutex_;
  std::vector<std::shared_ptr<FlightStreamReader>> stream_readers_;
  // Set only when Cancel() actually interrupts an in-progress fetch (see Cancel()),
  // so GetNext() can tell a cancellation apart from a normal end of stream.
  std::atomic<bool> cancelled_{false};
  // True for the whole duration of a fetch operation (see FetchGuard below), so
  // Cancel() can tell an in-progress fetch apart from an idle statement: whether the
  // background producers have finished pulling data from the server is not the
  // same thing, and using it as a proxy raced with producers for small/fast
  // queries, causing Cancel() to fire on a statement nothing was fetching from.
  std::atomic<bool> fetch_in_progress_{false};

 public:
  FlightStreamChunkBuffer(FlightSqlClient& flight_sql_client,
                          const FlightClientOptions& client_options,
                          const FlightCallOptions& call_options,
                          const std::shared_ptr<FlightInfo>& flight_info,
                          size_t queue_capacity = 5);

  ~FlightStreamChunkBuffer();

  void Close();

  // Cancels the underlying DoGet stream(s) so any producer thread blocked on a
  // network read returns promptly, then closes the queue. Safe to call from a
  // different thread than the one fetching rows.
  void Cancel();

  bool GetNext(FlightStreamChunk* chunk);

  // RAII marker for the full duration of a fetch operation, which may call GetNext()
  // more than once to walk across several chunks. Holding this guard for that whole
  // span, rather than only while a single GetNext() call is blocked, lets Cancel()
  // interrupt a fetch even in the gap between two chunk pops (e.g. while rows from
  // an already-buffered chunk are still being consumed).
  class FetchGuard {
   public:
    explicit FetchGuard(FlightStreamChunkBuffer& buffer) : buffer_(buffer) {
      buffer_.fetch_in_progress_ = true;
    }
    FetchGuard(const FetchGuard&) = delete;
    FetchGuard& operator=(const FetchGuard&) = delete;
    ~FetchGuard() { buffer_.fetch_in_progress_ = false; }

   private:
    FlightStreamChunkBuffer& buffer_;
  };
};

}  // namespace arrow::flight::sql::odbc
