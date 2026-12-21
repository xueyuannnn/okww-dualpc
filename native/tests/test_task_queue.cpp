#include "runtime/task_queue.hpp"
#include "../ui/queue_plans.hpp"
#include <QtTest>
using namespace okww::runtime;
class TaskQueueTests final : public QObject {
    Q_OBJECT
  private slots:
    void retryLimitContinuesOnlyAfterIdle(){
        TaskQueue queue;
        const auto first=queue.add("A","A",{{"F2",17}});
        const auto next=queue.add("B","B",{});
        QVERIFY(queue.configure(next,1,TaskQueue::Prerequisite::PreviousFailed));
        QVERIFY(queue.begin());
        for(int attempt=0;attempt<3;++attempt){
            auto item=queue.dispatch();QVERIFY(item);QCOMPARE(item->id,first);
            QCOMPARE(item->config["F2"].toInt(),17);
            QCOMPARE(item->recoveryAttempts,attempt);
            QVERIFY(queue.started(first));
            QVERIFY(queue.handleFailure(first,"simulated failure",2)==
                (attempt<2?TaskQueue::FailureAction::Retry:TaskQueue::FailureAction::Finished));
            QVERIFY(!queue.dispatch());
            QCOMPARE(queue.items().front().completedRuns,0);
            if(attempt<2){
                TaskQueue restored;QVERIFY(restored.restore(queue.toJson()));
                QVERIFY(restored.items().front().status==TaskQueue::Status::Paused);
                QVERIFY(!queue.remove(first));
            }
            queue.engineIdle();
        }
        QVERIFY(queue.items().front().status==TaskQueue::Status::Failed);
        auto item=queue.dispatch();QVERIFY(item);QCOMPARE(item->id,next);
        QCOMPARE(item->recoveryAttempts,0);
    }
    void queueRetryImmediateLegacyAndManualPause(){
        for(int limit:{-1,0,3}){
            TaskQueue queue;const auto first=queue.add("A","A",{});const auto next=queue.add("B","B",{});
            QVERIFY(queue.begin());QVERIFY(queue.dispatch());QVERIFY(queue.started(first));
            const auto result=queue.handleFailure(first,"failure",limit);
            if(limit>0){QVERIFY(result==TaskQueue::FailureAction::Retry);queue.requestPause();}
            queue.engineIdle();
            if(limit==0){QVERIFY(queue.dispatch());QCOMPARE(queue.activeId(),next);}
            else QVERIFY(!queue.dispatch());
        }
    }
    void planEditsStayIsolatedAndRecoverAfterReopen() {
        namespace book=okww::queue_plans;
        TaskQueue queue;
        const auto first=queue.add("A","A",{{"count",1}});
        const auto second=queue.add("B","B",{{"count",2}});
        const auto recipe=queue.toJson();
        QJsonObject prefs{{book::plansKey,QJsonArray{QJsonObject{{"name","A"},{"queue",recipe}},
                                                   QJsonObject{{"name","B"},{"queue",recipe}}}},
                         {"theme","dark"}};
        QVERIFY(book::stage(prefs,recipe)); // unnamed draft
        prefs[book::activeKey]="A";
        QVERIFY(queue.move(second,0)); QVERIFY(queue.setEnabled(first,false));
        QVERIFY(queue.configure(first,4,TaskQueue::Prerequisite::PreviousSucceeded));
        queue.setContinueOnFailure(true);
        QVERIFY(book::stage(prefs,queue.toJson()));
        QString error;
        TaskQueue reopened;QVERIFY(book::load(prefs,reopened,&error));
        QCOMPARE(reopened.toJson(),queue.toJson());
        QCOMPARE(prefs["theme"].toString(),QString("dark"));
        auto array=prefs[book::plansKey].toArray();
        QCOMPARE(array[0].toObject()["name"].toString(),QString("A"));
        QCOMPARE(array[1].toObject()["queue"].toObject(),recipe);
        prefs[book::activeKey]="B";
        QVERIFY(book::load(prefs,reopened,&error));QCOMPARE(reopened.toJson(),recipe);
        prefs.remove(book::activeKey);
        QVERIFY(book::load(prefs,reopened,&error));QCOMPARE(reopened.toJson(),recipe);
        prefs[book::activeKey]="missing";
        const auto prior=prefs;QVERIFY(!book::stage(prefs,recipe));QCOMPARE(prior,prefs);
        QVERIFY(!book::load(prefs,reopened,&error));QCOMPARE(reopened.toJson(),recipe);
    }
    void namedSaveAsKeepsOriginalAndSameNameUpdatesInPlace(){
        namespace book=okww::queue_plans;
        TaskQueue work;
        work.add("DailyTask2","每日任务",{});const auto original=work.toJson();
        QJsonObject prefs;
        QVERIFY(book::journal(prefs,original));
        QVERIFY(book::saveNamed(prefs,"日常",original));
        QCOMPARE(prefs[book::plansKey].toArray().size(),1);
        QVERIFY(!prefs.contains(book::draftKey));
        work.add("TacetTask2","无音区",{});
        QVERIFY(book::journal(prefs,work.toJson()));
        QCOMPARE(prefs[book::plansKey].toArray().first().toObject()["queue"].toObject(),original);
        TaskQueue reopened;QVERIFY(book::loadWorking(prefs,reopened,nullptr));
        QCOMPARE(reopened.toJson(),work.toJson());
        QVERIFY(book::saveNamed(prefs,"日常加无音区",work.toJson()));
        QVERIFY(!prefs.contains(book::workingKey));
        QCOMPARE(prefs[book::plansKey].toArray().size(),2);
        QCOMPARE(prefs[book::plansKey].toArray().first().toObject()["queue"].toObject(),original);
        QVERIFY(work.configure(work.items().last().id,2,TaskQueue::Prerequisite::Always));
        QVERIFY(book::saveNamed(prefs,"日常加无音区",work.toJson()));
        QCOMPARE(prefs[book::plansKey].toArray().size(),2);
        QVERIFY(book::load(prefs,reopened,nullptr));QCOMPARE(reopened.items().last().repeats,2);
    }
    void brokenPlanAndDraftCannotBeOverwrittenByLaterEdits() {
        namespace book=okww::queue_plans;
        const QJsonObject unreadable{{"schema",99},{"items",QJsonArray{}}};
        const QJsonArray entries{QJsonObject{{"name","broken"},{"queue",unreadable}}};
        TaskQueue queue;
        queue.add("A","A",{});
        const auto draft=queue.toJson();
        QJsonObject prefs{{book::activeKey,"broken"},{book::plansKey,entries},{book::draftKey,draft}};
        TaskQueue current;
        QVERIFY(!book::load(prefs,current,nullptr));
        book::recover(prefs,current);
        QVERIFY(!prefs.contains(book::activeKey));QCOMPARE(current.toJson(),draft);
        prefs[book::draftKey]=unreadable;
        book::recover(prefs,current);
        QVERIFY(current.items().isEmpty());QVERIFY(!prefs.contains(book::draftKey));
        current.add("B","B",{});
        QVERIFY(book::stage(prefs,current.toJson()));
        QCOMPARE(prefs[book::plansKey].toArray(),entries);
        QCOMPARE(prefs["queue_unreadable_draft"].toObject(),unreadable);
        QCOMPARE(prefs[book::draftKey].toObject(),current.toJson());
    }
    void planProgressNeverReplaysDispatchedRows() {
        namespace book=okww::queue_plans;
        TaskQueue queue;
        const auto first=queue.add("A","AA",{{"count",9}});
        const auto second=queue.add("B","BB",{{"count",3}});
        const auto original=queue.toJson();
        QJsonObject prefs{{book::plansKey,QJsonArray{QJsonObject{{"name","demo"},{"queue",original}}}},
                          {book::activeKey,"demo"}};
        QVERIFY(queue.begin());QVERIFY(queue.dispatch());QVERIFY(queue.started(first));
        QVERIFY(queue.finished(first,TaskQueue::Status::Completed));queue.engineIdle();
        QVERIFY(queue.dispatch());QVERIFY(queue.started(second));
        QVERIFY(book::stage(prefs,queue.toJson()));
        TaskQueue reopened;QString error;QVERIFY(book::load(prefs,reopened,&error));
        QVERIFY(!reopened.running());QCOMPARE(reopened.items()[0].status,TaskQueue::Status::Completed);
        QCOMPARE(reopened.items()[1].status,TaskQueue::Status::Paused);
        QCOMPARE(book::recipe(reopened.toJson()),original);
        auto saved=prefs[book::plansKey].toArray()[0].toObject();
        QCOMPARE(saved["queue"].toObject(),original);QVERIFY(saved.contains("session"));
        saved["session"]=TaskQueue{}.toJson();prefs[book::plansKey]=QJsonArray{saved};
        const auto previous=reopened.toJson();
        QVERIFY(!book::load(prefs,reopened,&error));QCOMPARE(reopened.toJson(),previous);
    }
    void replaceSnapshotIsScopedAndCannotChangeStartedItems() {
        using P=TaskQueue::Prerequisite;
        TaskQueue queue;
        const QJsonObject first{{"Run Stable Protocol",false},{"Team List","a,b,c"}};
        const QJsonObject other{{"Run Stable Protocol",true},{"Team List","d,e,f"}};
        const auto a=queue.add("MatrixTask","矩阵",first);
        const auto b=queue.add("MatrixTask","矩阵",first);
        QVERIFY(queue.configure(a,2,P::Always));
        QVERIFY(!queue.replaceSnapshot(a,"TowerTask",other));
        QVERIFY(!queue.replaceSnapshot(a,"MatrixTask",{{"Run Stable Protocol","false"}}));
        QVERIFY(!queue.replaceSnapshot(a,"MatrixTask",{}));
        QVERIFY(queue.replaceSnapshot(a,"MatrixTask",other));
        QCOMPARE(queue.items()[0].id,a);QCOMPARE(queue.items()[0].repeats,2);
        QCOMPARE(queue.items()[0].config,other);QCOMPARE(queue.items()[1].config,first);
        QVERIFY(queue.begin());QVERIFY(queue.dispatch());
        QVERIFY(!queue.replaceSnapshot(a,"MatrixTask",first));
        QVERIFY(!queue.replaceSnapshot(b,"MatrixTask",other));
        QVERIFY(queue.finished(a,TaskQueue::Status::Completed));queue.requestPause();
        QVERIFY(!queue.replaceSnapshot(a,"MatrixTask",first));queue.engineIdle();
        QVERIFY(!queue.replaceSnapshot(a,"MatrixTask",first));
        QVERIFY(queue.replaceSnapshot(b,"MatrixTask",other));
    }
    void battleChoiceIsLocalToAnUnstartedDungeonSnapshot() {
        const QJsonObject original{{"Battle Start Mode","legacy"},{"Start with F",true},{"Auto Combat",false}};
        TaskQueue q;
        const auto first=q.add("TowerTask","A",original), second=q.add("TowerTask","B",original);
        const auto script=q.add("script:local","S",original),missing=q.add("WastesTask","C",{});
        QVERIFY(!q.configureBattleStart(script,"forced_f"));QVERIFY(!q.configureBattleStart(missing,"recognition"));
        QVERIFY(!q.configureBattleStart(first,"unrecognized"));QVERIFY(!q.configureBattleStart("no-id","forced_f"));
        QVERIFY(q.configureBattleStart(first,"off"));QVERIFY(!q.begin());QVERIFY(!q.running());
        TaskQueue offCopy;QVERIFY(offCopy.restore(q.toJson()));QVERIFY(!offCopy.begin());
        QVERIFY(q.configureBattleStart(first,"forced_f"));QVERIFY(q.configureBattleStart(second,"recognition"));
        QCOMPARE(q.items()[0].config.value("Battle Start Mode").toString(),QString("forced_f"));
        QCOMPARE(q.items()[1].config.value("Battle Start Mode").toString(),QString("recognition"));
        QVERIFY(q.configureBattleStart(first,"legacy"));QCOMPARE(q.items()[0].config,original);
        TaskQueue restored;QVERIFY(restored.restore(q.toJson()));
        QCOMPARE(restored.items()[1].config,q.items()[1].config);
        QVERIFY(restored.configure(first,2,TaskQueue::Prerequisite::Always));
        QVERIFY(restored.begin());QCOMPARE(restored.dispatch()->id,first);QVERIFY(restored.started(first));
        QVERIFY(!restored.configureBattleStart(second,"forced_f"));
        restored.requestPause();QVERIFY(restored.finished(first,TaskQueue::Status::Completed));
        QVERIFY(!restored.configureBattleStart(first,"recognition"));restored.engineIdle();
        QVERIFY(!restored.configureBattleStart(first,"recognition"));
        QVERIFY(restored.configureBattleStart(second,"forced_f"));
    }
    void repeatsPauseAtRealIdleAndPersist() {
        using P=TaskQueue::Prerequisite; using S=TaskQueue::Status;
        TaskQueue q;
        auto a=q.add("A","A",{{"count",9}});auto b=q.add("B","B",{});
        QVERIFY(q.configure(a,2,P::Always));QVERIFY(q.configure(b,1,P::PreviousSucceeded));
        QVERIFY(!q.configure(a,0,P::Always));QVERIFY(!q.configure(a,1000,P::Always));
        QVERIFY(q.begin());QCOMPARE(q.dispatch()->id,a);QVERIFY(q.started(a));QVERIFY(!q.configure(b,2,P::Always));
        q.requestPause();QVERIFY(q.finished(a,S::Completed));QVERIFY(!q.dispatch());q.engineIdle();
        QVERIFY(!q.running());QCOMPARE(q.items()[0].completedRuns,1);QCOMPARE(q.items()[0].status,S::Waiting);
        TaskQueue restored;QVERIFY(restored.restore(q.toJson()));QVERIFY(restored.begin());QCOMPARE(restored.dispatch()->id,a);
        QCOMPARE(restored.items()[0].config.value("count").toInt(),9);
        QVERIFY(restored.started(a));QVERIFY(restored.finished(a,S::Completed));restored.engineIdle();
        QCOMPARE(restored.items()[0].completedRuns,2);QCOMPARE(restored.dispatch()->id,b);
        QVERIFY(restored.finished(b,S::Completed));QVERIFY(restored.failWhileSettling("failure"));restored.engineIdle();
        QCOMPARE(restored.items()[1].completedRuns,0);QCOMPARE(restored.items()[1].status,S::Failed);
    }
    void conditionsRespectOrderAndDisabledRows() {
        using P=TaskQueue::Prerequisite;using S=TaskQueue::Status;
        TaskQueue q;auto a=q.add("A","A",{});auto b=q.add("B","B",{});auto c=q.add("C","C",{});auto d=q.add("D","D",{});
        QVERIFY(q.setEnabled(b,false));QVERIFY(q.configure(c,1,P::PreviousFailed));QVERIFY(q.configure(d,1,P::PreviousFailed));
        q.setContinueOnFailure(true);QVERIFY(q.begin());QCOMPARE(q.dispatch()->id,a);
        QVERIFY(q.finished(a,S::Failed,"error"));q.engineIdle();QCOMPARE(q.dispatch()->id,c);
        QVERIFY(q.finished(c,S::Completed));q.engineIdle();QVERIFY(!q.dispatch());QCOMPARE(q.items().last().status,S::Skipped);
        auto invalid=q.toJson();auto items=invalid["items"].toArray();auto first=items[0].toObject();first["repeats"]=0;
        items[0]=first;invalid["items"]=items;QVERIFY(!q.restore(invalid));QCOMPARE(q.items()[0].repeats,1);
    }
    void dispatchWaitsForIdleAndPreservesOrder() {
        TaskQueue q;
        auto a=q.add("A","A",{{"value",1}}), b=q.add("B","B",{{"value",2}});
        QVERIFY(q.begin()); QCOMPARE(q.dispatch()->id,a); QVERIFY(!q.dispatch());
        QVERIFY(q.started(a)); QVERIFY(!q.finished(b,TaskQueue::Status::Completed));
        QVERIFY(q.finished(a,TaskQueue::Status::Completed)); QVERIFY(!q.dispatch());
        q.engineIdle(); QCOMPARE(q.dispatch()->id,b);
    }
    void pauseAtBoundaryAndFailedTaskStop() {
        TaskQueue q; auto a=q.add("A","A",{}); auto b=q.add("B","B",{});
        QVERIFY(q.begin()); QCOMPARE(q.dispatch()->id,a); QVERIFY(q.started(a));
        q.requestPause(); QVERIFY(q.pausePending()); QVERIFY(!q.move(b,0));
        QVERIFY(q.finished(a,TaskQueue::Status::Completed)); q.engineIdle();
        QVERIFY(!q.running()); QVERIFY(q.resume()); QCOMPARE(q.dispatch()->id,b);
        QVERIFY(q.started(b)); QVERIFY(q.finished(b,TaskQueue::Status::Failed,"error"));
        q.engineIdle(); QVERIFY(!q.running());
    }
    void restoreIsAtomicAndNeverAutomaticallyResumesRunningTask() {
        TaskQueue q; auto a=q.add("A","A",{{"choice",3}});
        QVERIFY(q.begin()); QCOMPARE(q.dispatch()->id,a); QVERIFY(q.started(a));
        const auto saved=q.toJson(); TaskQueue restored; QString error;
        QVERIFY(restored.restore(saved,&error)); QVERIFY(!restored.running());
        QCOMPARE(restored.items()[0].status,TaskQueue::Status::Paused);
        QCOMPARE(restored.items()[0].config["choice"].toInt(),3);
        auto invalid=saved; auto list=invalid["items"].toArray(); list.append(list.first()); invalid["items"]=list;
        QVERIFY(!restored.restore(invalid,&error)); QCOMPARE(restored.items().size(),1);
    }
    void pendingStartIsNotRestoredAsSafeToRun() {
        TaskQueue q; auto id=q.add("A","A",{});
        QVERIFY(q.begin()); QCOMPARE(q.dispatch()->id,id);
        TaskQueue restored; QVERIFY(restored.restore(q.toJson()));
        QCOMPARE(restored.items()[0].status,TaskQueue::Status::Paused);
    }
    void completionPendingCleanupRequiresAcknowledgementAfterReload() {
        TaskQueue q; auto id=q.add("A","A",{});
        QVERIFY(q.begin()); QVERIFY(q.dispatch()); QVERIFY(q.started(id));
        QVERIFY(q.finished(id,TaskQueue::Status::Completed));
        TaskQueue restored; QVERIFY(restored.restore(q.toJson()));
        QCOMPARE(restored.items()[0].status,TaskQueue::Status::Paused);
    }
    void globalInterruptPreservesItemAndRequiresExplicitRequeue() {
        TaskQueue q; const auto id=q.add("A","A",{{"choice",3}});
        QVERIFY(q.begin()); QVERIFY(q.dispatch()); QVERIFY(q.started(id));
        QVERIFY(q.interrupted(id,"paused")); q.engineIdle();
        QVERIFY(!q.running()); QCOMPARE(q.items().first().status,TaskQueue::Status::Paused);
        QCOMPARE(q.items().first().config["choice"].toInt(),3);
        QVERIFY(q.requeue(id)); QCOMPARE(q.items().first().status,TaskQueue::Status::Waiting);
    }
    void cleanupFailureCannotRemainCompleted() {
        TaskQueue q; auto id=q.add("A","A",{});
        QVERIFY(q.begin()); QVERIFY(q.dispatch()); QVERIFY(q.started(id));
        QVERIFY(q.finished(id,TaskQueue::Status::Completed));
        QVERIFY(q.failWhileSettling("cleanup failed")); q.engineIdle();
        QCOMPARE(q.items().first().status,TaskQueue::Status::Failed); QVERIFY(!q.running());
    }
};
QTEST_GUILESS_MAIN(TaskQueueTests)
#include "test_task_queue.moc"
