# Storage: each rule, its test, and whether it was seen red (2026-12-24)

The maintainer's rule is no mutant sweeps: a rule never seen red is broken by
hand once, and its own named test, run alone, is seen to fail. Where a rule had
no test of its own the forced test is written first. The left column says what
the code does when the rule is broken; the file is under `kvasir/`.

Seen red: 6 of 84. "written, not built" is a test or check of 2026-12-24
that has not been compiled yet.

Three have no test, and why:

- 63: the line could never matter. `_redefined` is set after the last step that
  can fail, so a failed definition never leaves one. The line is removed and the
  rule retired. To check it: in `exec/session.cpp` only `alter_database` and
  `drop_database` set it, each as its last step, and `commit_answered` takes it.
  The line was in the catch of `define()`; it went in 04f707f.
- 75: no behaviour shows it. A commit already answered would be kept in memory
  until its deadline, ten seconds at most; nothing reads it.
- 83: `~Node` running what commits are still queued. It needs a commit on its way
  at the moment the node goes, which a test outside `Node` cannot force. To settle:
  a seam for it, or the maintainer's word that ASan before a release is enough.

| # | the rule broken | file | test | red seen |
|---|---|---|---|---|
| 1 | settled row stamped with the local commit | txn/store.cpp | TxnStore.ASettledCommitLeavesWhatTheAgreementHolds | yes |
| 2 | settled name not let go | txn/store.cpp | TxnStore.ASettledCommitFreesANameItsRowKept | yes |
| 3 | settling leaves AUTO_INCREMENT | txn/store.cpp | TxnStore.ACommitCarriesItsTablesCounters | yes |
| 4 | settling leaves the row id | txn/store.cpp | TxnStore.ACommitCarriesItsTablesCounters | no; test written, not built |
| 5 | settling writes a dropped table's rows | txn/store.cpp | TxnStore.ASettledCommitDoesNotBringBackADroppedTable | yes |
| 6 | a name stamped with the local commit | txn/store.cpp | TxnStore.APreparedCommitTellsTheUniqueNamesItChanges | yes |
| 7 | a row stamped with the local commit | txn/store.cpp | TxnStore.ARowIsPreparedAgainstTheStampItWasCommittedAt | yes |
| 8 | opening leaves AUTO_INCREMENT | txn/store.cpp | TxnStore.AnOpenedTableIsAsTheAgreementHeldIt | no |
| 9 | opening leaves the row id | txn/store.cpp | TxnStore.AnOpenedTableIsAsTheAgreementHeldIt | no |
| 10 | opening keeps deleted rows | txn/store.cpp | TxnStore.AnOpenedTableIsAsTheAgreementHeldIt | no; test written, not built |
| 11 | opened row stamped with the local commit | txn/store.cpp | TxnStore.AnOpenedTableIsAsTheAgreementHeldIt | no |
| 12 | a refused commit is rolled back unread | txn/ledger_commits.cpp | LedgerCommits.ARefusedCommitBringsTheStoreUpToTheLedger | no |
| 13 | an unknown commit is rolled back unread | txn/ledger_commits.cpp | LedgerCommits.AnUnknownCommitHoldsItsLocksUntilItsRowsAreRead | no |
| 14 | finished at stamp 1 | txn/ledger_commits.cpp | LedgerCommits.ACommitIsAnsweredOnceItsRowsAreSeen | no |
| 15 | a name not known is not read | txn/ledger_commits.cpp | LedgerCommits.ARefusedCommitBringsTheStoreUpToTheLedger | no |
| 16 | a failed settling read is not tried again | txn/ledger_commits.cpp | LedgerCommits.AnUnknownCommitHoldsItsLocksUntilItsRowsAreRead | no |
| 17 | no deadline | txn/ledger_commits.cpp | LedgerCommits.AClientIsAnsweredByTheDeadlineAndOnlyOnce | no |
| 18 | counters lost on settling | txn/ledger_commits.cpp | TxnRangesLedgerSim.ARefusedCommitLeavesTheStoreWithWhatTheRangesHold | no |
| 19 | stop tells nobody | txn/ledger_commits.cpp | LedgerCommits.StoppingAnswersThoseWaitingAndSendsNothingMore | no |
| 20 | the row id is not committed | txn/ranges_ledger.cpp | TxnRangesLedgerSim.CountersRiseAndRefuseNobody | no |
| 21 | a dead node's commit is not finished | txn/ranges_ledger.cpp | TxnRangesLedgerSim.AReadFinishesTheCommitOfADeadNode | no |
| 22 | a name's intent is not met | txn/ranges_ledger.cpp | TxnRangesLedgerSim.AReadFinishesTheCommitOfADeadNode | no |
| 23 | a whole table without its names | txn/ranges_ledger.cpp | TxnRangesLedgerSim.AWholeTableIsRead | no |
| 24 | a whole table without its counters | txn/ranges_ledger.cpp | TxnRangesLedgerSim.AWholeTableIsRead | no |
| 25 | a damaged row is not told | txn/ranges_ledger.cpp | TxnRangesLedgerSim.ARowThatIsNotOneIsToldAndNotGiven | no |
| 26 | a laid table is not listed | txn/slot_ranges.cpp | TxnSlotRangesSim.ATableOnlyLaidHasItsRangeListed | no; test written, not built |
| 27 | the catalog's own range is not listed | txn/slot_ranges.cpp | TxnSlotRangesSim.ASlotsRangesAreWhatTheCatalogHoldsNow | no |
| 28 | a damaged catalog is not told | txn/slot_ranges.cpp | TxnSlotRangesSim.ADamagedDefinitionIsToldAndIsNoList | no |
| 29 | bytes after a row pass | txn/row_codec.cpp | TxnRowCodec.DamagedBytesAreRefused | no |
| 30 | a column's presence unchecked | txn/row_codec.cpp | TxnRowCodec.DamagedBytesAreRefused | no; test written, not built |
| 31 | a key's column unchecked | catalog/catalog_codec.cpp | CatalogCodec.DamagedBytesAreRefused | no |
| 32 | bytes after a table pass | catalog/catalog_codec.cpp | CatalogCodec.DamagedBytesAreRefused | no |
| 33 | an enumeration unchecked | catalog/catalog_codec.cpp | CatalogCodec.DamagedBytesAreRefused | no |
| 34 | a counter may fall | txn/range_commit.cpp | TxnRangeCommit.ACounterRisesAndRefusesNobody | no |
| 35 | a counter refuses | txn/range_commit.cpp | TxnRangeCommit.ACounterRisesAndRefusesNobody | no; test written, not built |
| 36 | a laid counter does not rise | txn/range_commit.cpp | TxnRangeCommit.ALaysCounterOutlivesItsAbort | no |
| 37 | a retried lay is judged by a counter | txn/range_commit.cpp | TxnRangeCommit.ALaysCounterOutlivesItsAbort | no |
| 38 | settling makes a table whatever was read | txn/store.cpp | TxnStore.ASettledCommitMakesNoTableTheCatalogLacks | no |
| 39 | settling leaves the tables made and dropped | txn/store.cpp | TxnStore.ASettledCommitMakesATableTheCatalogHolds | no |
| 40 | a commit leaves the tables made and dropped | txn/store.cpp | TxnStore.ATableIsMadeWithTheCommitThatMakesIt | no |
| 41 | a dropped table keeps its rows | txn/store.cpp | TxnStore.ATableIsDroppedOnlyWithTheCommitThatDropsIt | no |
| 42 | a made table has no making | txn/store.cpp | TxnStore.ATableIsMadeWithTheCommitThatMakesIt | no |
| 43 | the latest row is a deleted one's | txn/store.cpp | TxnStore.TheLatestCommittedRowIsReadWithItsStamp | no |
| 44 | the latest row is always copied | txn/store.cpp | TxnStore.TheLatestCommittedRowIsReadWithItsStamp | no |
| 45 | latest keys include the deleted | txn/store.cpp | TxnStore.TheLatestCommittedRowIsReadWithItsStamp | no |
| 46 | latest keys pass their prefix | txn/store.cpp | TxnStore.TheLatestCommittedRowIsReadWithItsStamp | no |
| 47 | ALTER DATABASE of none makes it | catalog/catalog.cpp | CatalogCatalog.AlteringADatabaseChangesItsDefaultsOnly | no |
| 48 | DROP DATABASE leaves its tables | catalog/catalog.cpp | CatalogCatalog.ADatabaseTakesItsTablesWithIt | no |
| 49 | DROP DATABASE does not count | catalog/catalog.cpp | CatalogCatalog.ADatabaseTakesItsTablesWithIt | no |
| 50 | DROP DATABASE does not lock its row first | catalog/catalog.cpp | CatalogCatalog.DroppingADatabaseBeingMadeWaits | no; test written, not built |
| 51 | CREATE TABLE in no database | catalog/catalog.cpp | CatalogCatalog.TablesLiveInTheirDatabase | no |
| 52 | CREATE TABLE does not write its database's row | catalog/catalog.cpp | CatalogDdlSim.ATableIsNotMadeInADatabaseDroppedAtThatMoment | no |
| 53 | DROP TABLE drops some and is refused none | catalog/catalog.cpp | CatalogCatalog.DropTablesIsAllOrNone | no |
| 54 | DROP TABLE does not tell the missing | catalog/catalog.cpp | CatalogCatalog.DropTablesIsAllOrNone | no |
| 55 | TRUNCATE keeps the counter | catalog/catalog.cpp | CatalogCatalog.TruncateMakesTheTableAnew | no |
| 56 | TRUNCATE keeps the old rows | catalog/catalog.cpp | CatalogCatalog.ATableGoneKeepsNoRows | no; test written, not built |
| 57 | an id held already is refused as a lock | catalog/catalog.cpp | CatalogCatalog.AnIdAlreadyHeldIsPassedOver | no |
| 58 | a table is not made | catalog/catalog.cpp | CatalogCatalog.ATableIsNotReadableToASnapshotOlderThanIt | no; test written, not built |
| 59 | a dropped table is not unmade | catalog/catalog.cpp | CatalogCatalog.ATableGoneKeepsNoRows | no; test written, not built |
| 60 | a definition is read once | catalog/catalog.cpp | CatalogCatalog.ADefinitionChangedByAnotherCommitIsReadAnew | no |
| 61 | a definition with nothing to do waits | exec/session.cpp | ExecSessionCommit.ADefinitionWithNothingToDoDoesNotWait | no |
| 62 | a failed definition keeps its locks | exec/session.cpp | ExecSessionCommit.ADefinitionWaitsForAnothersCommit | no |
| 63 | a failed definition is followed later | exec/session.cpp | none: retired | retired |
| 64 | a dropped database stays current | exec/session.cpp | ExecSessionCommit.ADefinitionComesWithItsCommit | no |
| 65 | the current database's new defaults unread | exec/session.cpp | ExecSessionCommit.ADefinitionComesWithItsCommit | no |
| 66 | a definition does not commit first | exec/session.cpp | ExecSessionCommit.WhatCommitsFirstRunsAfterwards | no |
| 67 | a definition waits by the row timeout | exec/session.cpp | ExecSessionCommit.ADefinitionWaitsByItsOwnTimeout | no |
| 68 | CREATE TABLE judges before its lock | exec/session.cpp | ExecSessionCommit.ADefinitionWaitsForAnothersCommit | no |
| 69 | ALTER DATABASE judges before its lock | exec/session.cpp | ExecSessionCommit.ADefinitionWaitsForAnothersCommit | no |
| 70 | opening serves without a table it cannot read | catalog/opening.cpp | CatalogOpening.OneThatCannotBeReadRefusesTheOpeningByName | no |
| 71 | opening asks for a table once | catalog/opening.cpp | CatalogOpening.ATableNotToBeHadYetIsAskedForAgain | no |
| 72 | opening reads every table at once | catalog/opening.cpp | CatalogOpening.SoManyAreReadAtOnceAndNoMore | no |
| 73 | opening tells before the last read is in | catalog/opening.cpp | CatalogOpening.ARefusalWaitsForTheReadsStillOut | no |
| 74 | opening forgets the counters | catalog/opening.cpp | CatalogOpening.EveryTableIsOpenedWithItsRowsAndCounters | no |
| 75 | the deadline keeps the commit | txn/ledger_commits.cpp | none | no test |
| 76 | an answered commit keeps its client | txn/ledger_commits.cpp | LedgerCommits.NothingOfTheClientsIsKeptOnceItIsAnswered | no |
| 77 | a commit after the stop is sent | txn/ledger_commits.cpp | LedgerCommits.StoppingAnswersThoseWaitingAndSendsNothingMore | no |
| 78 | a store that may not vote is served | server/storage.cpp | ServerStorage.AStoreThatMayNotVoteIsRefused | no |
| 79 | two tables of one slot share a range | server/storage.cpp | ServerStorage.TwoTablesInOneSlotHaveARangeEach | no |
| 80 | the catalog is another range | server/storage.cpp | ServerStorage.ACommitOfTwoRangesCutOffIsWholeOrNotAtAll | no; test written, not built |
| 81 | a stopped storage keeps its commits | server/storage.cpp | ServerStorage.AStoppedStorageTellsItsCommits | no; test written, not built |
| 82 | the open storage stays stopped | server/node.cpp | MysqlClient.* (a whole node; the first statement that commits) | no |
| 83 | the node goes with commits on their way | server/node.cpp | none | no test |
| 84 | the ranges are not served | server/node.cpp | MysqlClient.* (a whole node; the first statement that commits) | no |
