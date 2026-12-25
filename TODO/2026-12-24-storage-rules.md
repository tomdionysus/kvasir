# Storage: each rule, its test, and whether it was seen red (2026-12-24)

The maintainer's rule is no mutant sweeps: a rule never seen red is broken by
hand once, and its own named test, run alone, is seen to fail. Where a rule had
no test of its own the forced test is written first. The left column says what
the code does when the rule is broken; the file is under `kvasir/`.

Seen red: 82 of 84. The two others are 63 and 75.

Five stand apart, and why:

- 63: the line could never matter. `_redefined` is set after the last step that
  can fail, so a failed definition never leaves one. The line is removed and the
  rule retired. To check it: in `exec/session.cpp` only `alter_database` and
  `drop_database` set it, each as its last step, and `commit_answered` takes it.
  The line was in the catch of `define()`; it went in 04f707f.
- 75: no behaviour shows it. A commit already answered would be kept in memory
  until its deadline, ten seconds at most; nothing reads it.
- 82: `_ranges_io.restart()` after the opening. An io context stops when
  nothing it was given is left to do, and one that has stopped serves no commit.
  With the line taken out a node on the real clock still served: each agreement
  left its deadline's wait behind when it ended, and a timer counts as something
  to do. That was the network layer's inside, not a promise of it, and 0.16.0
  takes the wait back. A wait on a clock that says when it moves arms no timer, so there the
  context does stop; the test runs a whole node on such a clock, and without
  the line its first commit is never answered.
- 78: green when first broken, since the catalog cannot then be read and the
  opening is refused for that. The test now asks for the rule's own reason, and
  was red without it.
- 83: `~Node` running what commits are still queued, so that they let go of
  their clients before the clients' io context goes. The injected clock forces
  it, holding the ranges' thread while a second commit queues. The fault is a
  use of freed memory, so it was seen red under AddressSanitizer, once: a commit
  let go of by the ranges' io context reached its client's executor, gone. In a
  release build the test is no proof, so the gate that carries it must include
  the AddressSanitizer build.

| # | the rule broken | file | test | red seen |
|---|---|---|---|---|
| 1 | settled row stamped with the local commit | txn/store.cpp | TxnStore.ASettledCommitLeavesWhatTheAgreementHolds | yes |
| 2 | settled name not let go | txn/store.cpp | TxnStore.ASettledCommitFreesANameItsRowKept | yes |
| 3 | settling leaves AUTO_INCREMENT | txn/store.cpp | TxnStore.ACommitCarriesItsTablesCounters | yes |
| 4 | settling leaves the row id | txn/store.cpp | TxnStore.ACommitCarriesItsTablesCounters | yes |
| 5 | settling writes a dropped table's rows | txn/store.cpp | TxnStore.ASettledCommitDoesNotBringBackADroppedTable | yes |
| 6 | a name stamped with the local commit | txn/store.cpp | TxnStore.APreparedCommitTellsTheUniqueNamesItChanges | yes |
| 7 | a row stamped with the local commit | txn/store.cpp | TxnStore.ARowIsPreparedAgainstTheStampItWasCommittedAt | yes |
| 8 | opening leaves AUTO_INCREMENT | txn/store.cpp | TxnStore.AnOpenedTableIsAsTheAgreementHeldIt | yes |
| 9 | opening leaves the row id | txn/store.cpp | TxnStore.AnOpenedTableIsAsTheAgreementHeldIt | yes |
| 10 | opening keeps deleted rows | txn/store.cpp | TxnStore.AnOpenedTableIsAsTheAgreementHeldIt | yes |
| 11 | opened row stamped with the local commit | txn/store.cpp | TxnStore.AnOpenedTableIsAsTheAgreementHeldIt | yes |
| 12 | a refused commit is rolled back unread | txn/ledger_commits.cpp | LedgerCommits.ARefusedCommitBringsTheStoreUpToTheLedger | yes |
| 13 | an unknown commit is rolled back unread | txn/ledger_commits.cpp | LedgerCommits.AnUnknownCommitHoldsItsLocksUntilItsRowsAreRead | yes |
| 14 | finished at stamp 1 | txn/ledger_commits.cpp | LedgerCommits.ACommitIsAnsweredOnceItsRowsAreSeen | yes |
| 15 | a name not known is not read | txn/ledger_commits.cpp | LedgerCommits.ARefusedCommitBringsTheStoreUpToTheLedger | yes |
| 16 | a failed settling read is not tried again | txn/ledger_commits.cpp | LedgerCommits.AnUnknownCommitHoldsItsLocksUntilItsRowsAreRead | yes |
| 17 | no deadline | txn/ledger_commits.cpp | LedgerCommits.AClientIsAnsweredByTheDeadlineAndOnlyOnce | yes |
| 18 | counters lost on settling | txn/ledger_commits.cpp | TxnRangesLedgerSim.ARefusedCommitLeavesTheStoreWithWhatTheRangesHold | yes |
| 19 | stop tells nobody | txn/ledger_commits.cpp | LedgerCommits.StoppingAnswersThoseWaitingAndSendsNothingMore | yes |
| 20 | the row id is not committed | txn/ranges_ledger.cpp | TxnRangesLedgerSim.CountersRiseAndRefuseNobody | yes |
| 21 | a dead node's commit is not finished | txn/ranges_ledger.cpp | TxnRangesLedgerSim.AReadFinishesTheCommitOfADeadNode | yes |
| 22 | a name's intent is not met | txn/ranges_ledger.cpp | TxnRangesLedgerSim.AReadFinishesTheCommitOfADeadNode | yes |
| 23 | a whole table without its names | txn/ranges_ledger.cpp | TxnRangesLedgerSim.AWholeTableIsRead | yes |
| 24 | a whole table without its counters | txn/ranges_ledger.cpp | TxnRangesLedgerSim.AWholeTableIsRead | yes |
| 25 | a damaged row is not told | txn/ranges_ledger.cpp | TxnRangesLedgerSim.ARowThatIsNotOneIsToldAndNotGiven | yes |
| 26 | a laid table is not listed | txn/slot_ranges.cpp | TxnSlotRangesSim.ATableOnlyLaidHasItsRangeListed | yes |
| 27 | the catalog's own range is not listed | txn/slot_ranges.cpp | TxnSlotRangesSim.ASlotsRangesAreWhatTheCatalogHoldsNow | yes |
| 28 | a damaged catalog is not told | txn/slot_ranges.cpp | TxnSlotRangesSim.ADamagedDefinitionIsToldAndIsNoList | yes |
| 29 | bytes after a row pass | txn/row_codec.cpp | TxnRowCodec.DamagedBytesAreRefused | yes |
| 30 | a column's presence unchecked | txn/row_codec.cpp | TxnRowCodec.DamagedBytesAreRefused | yes |
| 31 | a key's column unchecked | catalog/catalog_codec.cpp | CatalogCodec.DamagedBytesAreRefused | yes |
| 32 | bytes after a table pass | catalog/catalog_codec.cpp | CatalogCodec.DamagedBytesAreRefused | yes |
| 33 | an enumeration unchecked | catalog/catalog_codec.cpp | CatalogCodec.DamagedBytesAreRefused | yes |
| 34 | a counter may fall | txn/range_commit.cpp | TxnRangeCommit.ACounterRisesAndRefusesNobody | yes |
| 35 | a counter refuses | txn/range_commit.cpp | TxnRangeCommit.ACounterRisesAndRefusesNobody | yes |
| 36 | a laid counter does not rise | txn/range_commit.cpp | TxnRangeCommit.ALaysCounterOutlivesItsAbort | yes |
| 37 | a retried lay is judged by a counter | txn/range_commit.cpp | TxnRangeCommit.ALaysCounterOutlivesItsAbort | yes |
| 38 | settling makes a table whatever was read | txn/store.cpp | TxnStore.ASettledCommitMakesNoTableTheCatalogLacks | yes |
| 39 | settling leaves the tables made and dropped | txn/store.cpp | TxnStore.ASettledCommitMakesATableTheCatalogHolds | yes |
| 40 | a commit leaves the tables made and dropped | txn/store.cpp | TxnStore.ATableIsMadeWithTheCommitThatMakesIt | yes |
| 41 | a dropped table keeps its rows | txn/store.cpp | TxnStore.ATableIsDroppedOnlyWithTheCommitThatDropsIt | yes |
| 42 | a made table has no making | txn/store.cpp | TxnStore.ATableIsMadeWithTheCommitThatMakesIt | yes |
| 43 | the latest row is a deleted one's | txn/store.cpp | TxnStore.TheLatestCommittedRowIsReadWithItsStamp | yes |
| 44 | the latest row is always copied | txn/store.cpp | TxnStore.TheLatestCommittedRowIsReadWithItsStamp | yes |
| 45 | latest keys include the deleted | txn/store.cpp | TxnStore.TheLatestCommittedRowIsReadWithItsStamp | yes |
| 46 | latest keys pass their prefix | txn/store.cpp | TxnStore.TheLatestCommittedRowIsReadWithItsStamp | yes |
| 47 | ALTER DATABASE of none makes it | catalog/catalog.cpp | CatalogCatalog.AlteringADatabaseChangesItsDefaultsOnly | yes |
| 48 | DROP DATABASE leaves its tables | catalog/catalog.cpp | CatalogCatalog.ADatabaseTakesItsTablesWithIt | yes |
| 49 | DROP DATABASE does not count | catalog/catalog.cpp | CatalogCatalog.ADatabaseTakesItsTablesWithIt | yes |
| 50 | DROP DATABASE does not lock its row first | catalog/catalog.cpp | CatalogCatalog.DroppingADatabaseBeingMadeWaits | yes |
| 51 | CREATE TABLE in no database | catalog/catalog.cpp | CatalogCatalog.TablesLiveInTheirDatabase | yes |
| 52 | CREATE TABLE does not write its database's row | catalog/catalog.cpp | CatalogDdlSim.ATableIsNotMadeInADatabaseDroppedAtThatMoment | yes |
| 53 | DROP TABLE drops some and is refused none | catalog/catalog.cpp | CatalogCatalog.DropTablesIsAllOrNone | yes |
| 54 | DROP TABLE does not tell the missing | catalog/catalog.cpp | CatalogCatalog.DropTablesIsAllOrNone | yes |
| 55 | TRUNCATE keeps the counter | catalog/catalog.cpp | CatalogCatalog.TruncateMakesTheTableAnew | yes |
| 56 | TRUNCATE keeps the old rows | catalog/catalog.cpp | CatalogCatalog.ATableGoneKeepsNoRows | yes |
| 57 | an id held already is refused as a lock | catalog/catalog.cpp | CatalogCatalog.AnIdAlreadyHeldIsPassedOver | yes |
| 58 | a table is not made | catalog/catalog.cpp | CatalogCatalog.ATableIsNotReadableToASnapshotOlderThanIt | yes |
| 59 | a dropped table is not unmade | catalog/catalog.cpp | CatalogCatalog.ATableGoneKeepsNoRows | yes |
| 60 | a definition is read once | catalog/catalog.cpp | CatalogCatalog.ADefinitionChangedByAnotherCommitIsReadAnew | yes |
| 61 | a definition with nothing to do waits | exec/session.cpp | ExecSessionCommit.ADefinitionWithNothingToDoDoesNotWait | yes |
| 62 | a failed definition keeps its locks | exec/session.cpp | ExecSessionCommit.ADefinitionWaitsForAnothersCommit | yes |
| 63 | a failed definition is followed later | exec/session.cpp | none: retired | retired |
| 64 | a dropped database stays current | exec/session.cpp | ExecSessionCommit.ADefinitionComesWithItsCommit | yes |
| 65 | the current database's new defaults unread | exec/session.cpp | ExecSessionCommit.ADefinitionComesWithItsCommit | yes |
| 66 | a definition does not commit first | exec/session.cpp | ExecSessionCommit.WhatCommitsFirstRunsAfterwards | yes |
| 67 | a definition waits by the row timeout | exec/session.cpp | ExecSessionCommit.ADefinitionWaitsByItsOwnTimeout | yes |
| 68 | CREATE TABLE judges before its lock | exec/session.cpp | ExecSessionCommit.ADefinitionWaitsForAnothersCommit | yes |
| 69 | ALTER DATABASE judges before its lock | exec/session.cpp | ExecSessionCommit.ADefinitionWaitsForAnothersCommit | yes |
| 70 | opening serves without a table it cannot read | catalog/opening.cpp | CatalogOpening.OneThatCannotBeReadRefusesTheOpeningByName | yes |
| 71 | opening asks for a table once | catalog/opening.cpp | CatalogOpening.ATableNotToBeHadYetIsAskedForAgain | yes |
| 72 | opening reads every table at once | catalog/opening.cpp | CatalogOpening.SoManyAreReadAtOnceAndNoMore | yes |
| 73 | opening tells before the last read is in | catalog/opening.cpp | CatalogOpening.ARefusalWaitsForTheReadsStillOut | yes |
| 74 | opening forgets the counters | catalog/opening.cpp | CatalogOpening.EveryTableIsOpenedWithItsRowsAndCounters | yes |
| 75 | the deadline keeps the commit | txn/ledger_commits.cpp | none | no test |
| 76 | an answered commit keeps its client | txn/ledger_commits.cpp | LedgerCommits.NothingOfTheClientsIsKeptOnceItIsAnswered | yes |
| 77 | a commit after the stop is sent | txn/ledger_commits.cpp | LedgerCommits.StoppingAnswersThoseWaitingAndSendsNothingMore | yes |
| 78 | a store that may not vote is served | server/storage.cpp | ServerStorage.AStoreThatMayNotVoteIsRefused | yes |
| 79 | two tables of one slot share a range | server/storage.cpp | ServerStorage.TwoTablesInOneSlotHaveARangeEach | yes |
| 80 | the catalog is another range | server/storage.cpp | ServerStorage.ACommitOfTwoRangesCutOffIsWholeOrNotAtAll | yes |
| 81 | a stopped storage keeps its commits | server/storage.cpp | ServerStorage.AStoppedStorageTellsItsCommits | yes |
| 82 | the open storage stays stopped | server/node.cpp | MysqlClientTimeStands.ACommitIsServedThoughTheOpeningLeftNothingWaiting | yes |
| 83 | the node goes with commits on their way | server/node.cpp | MysqlClientNodeGoes.ACommitStillQueuedLetsGoOfItsClientFirst | yes, under ASan |
| 84 | the ranges are not served | server/node.cpp | MysqlClient.* (a whole node; the first statement that commits) | yes |
