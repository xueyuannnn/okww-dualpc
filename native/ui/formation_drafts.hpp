#pragma once

#include <QHash>
#include <QStringList>
#include <utility>

namespace okww::aurora {
// An edit belongs to the exact engine field, not to the currently visible row.
// In shared tower mode the lower-team field is intentionally the shared field.
// The upper-team draft therefore survives folding and unfolding the split view.
struct FormationDrafts {
    struct Edit {
        QStringList members;
        int focus = 0;
    };
    QHash<QString, Edit> pending;
    QHash<QString, int> lastGroup;
    static constexpr int matrixPreviewSlots = 4;
    int matrixRows = matrixPreviewSlots;
    // Only the active protocol participates in draft reservations. Retain the
    // other one in memory so even a partially selected team can be resumed.
    bool matrixStable = false;
    int inactiveMatrixRows = matrixPreviewSlots, inactiveMatrixSelection = 0;
    QHash<QString,Edit> inactiveMatrix;
    void activateMatrix(bool stable,int savedRows) {
        if(stable!=matrixStable){
            QHash<QString,Edit> outgoing;
            auto it=pending.begin();
            while(it!=pending.end()){
                if(it.key().startsWith("MatrixTask/")){
                    outgoing.insert(it.key(),it.value());
                    it=pending.erase(it);
                }else ++it;
            }
            pending.insert(inactiveMatrix);
            inactiveMatrix=std::move(outgoing);
            std::swap(matrixRows,inactiveMatrixRows);
            std::swap(lastGroup["MatrixTask"],inactiveMatrixSelection);
            matrixStable=stable;
        }
        const int n=qBound(matrixPreviewSlots,savedRows,capacity);
        matrixRows=qBound(matrixPreviewSlots,qMax(matrixRows,n),capacity);
    }
    static constexpr int capacity = 8;

    static QString id(const QString &mode,const QString &field,int index = 0) {
        return mode+'/'+field+(field=="Team List"?"/"+QString::number(index):QString{});
    }
    static QString matrix(int index) { return id("MatrixTask","Team List",index); }

    int count(const QString &mode) const {
        const auto prefix=mode+'/';
        int total=0;
        for(auto it=pending.cbegin();it!=pending.cend();++it)
            if(it.key().startsWith(prefix)) ++total;
        return total;
    }
    // Removing a matrix row changes the ordinal of later drafts. Do it only
    // after a successful engine write or explicit discard of an uncommitted row.
    void eraseMatrix(int row) {
        pending.remove(matrix(row));
        for(int i=row+1;i<matrixRows;++i){
            const auto old=matrix(i);
            if(pending.contains(old))pending.insert(matrix(i-1),pending.take(old));
        }
        matrixRows=qMax(matrixPreviewSlots,matrixRows-1);
        lastGroup["MatrixTask"]=qBound(0,row,matrixRows-1);
    }
};
} // namespace okww::aurora
