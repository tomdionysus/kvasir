//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "kvasir/txn/commits.h"

#include <boost/asio/post.hpp>
#include <utility>

namespace kvasir::txn {

void StoreCommits::commit(std::unique_ptr<Transaction> transaction, boost::asio::any_io_executor executor, Done done) {
  const auto answer = _store.commit(*transaction) ? Answer::committed : Answer::refused;
  boost::asio::post(executor, [done = std::move(done), answer] { done(answer); });
}

}  // namespace kvasir::txn
