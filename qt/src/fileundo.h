#pragma once

/*
 * Rox-Filer2-QT 1.0.20 - undo for file operations (Edit → Undo, Ctrl+Z).
 *
 * Every operation records how to revert it together with the identity of
 * what it produced (device, inode and, for files, size and modification
 * time). Undo checks that identity first: an item that was changed, replaced
 * or removed after the operation is left alone and reported, never
 * overwritten. Operations that overwrote data (Replace, folder merges) and
 * permanent deletions are not recorded because they cannot be reverted.
 *
 * Reverting a move between devices uses the same tracked FileJob as a normal
 * move, so the progress bar still ends only when the data is on the device.
 */

#include <QList>
#include <QObject>
#include <QString>

class QWidget;

class FileUndo final : public QObject
{
    Q_OBJECT
public:
    enum class Kind { Copy, Move, Trash, Rename, CreateFolder, CreateFile, Link };

    struct Step {
        QString from;        // original location (empty for creations)
        QString to;          // what the operation produced
        quint64 device = 0;  // identity of `to` right after the operation
        quint64 inode = 0;
        qint64 size = -1;    // regular files only
        qint64 mtimeNs = 0;
        bool directory = false;
        QString linkTarget;  // Link: the symlink's value
    };

    static FileUndo *instance();

    // Stat `to` now and build a step; returns false if `to` does not exist.
    static bool makeStep(const QString &from, const QString &to, Step *step);
    void record(Kind kind, const QList<Step> &steps);

    bool canUndo() const { return !m_stack.isEmpty(); }
    QString undoText() const;   // "Undo Move", or "Undo" when empty
    void undo(QWidget *parent);
    void clear();
    int depth() const { return int(m_stack.size()); }

    static constexpr int maxDepth = 50;

signals:
    void changed();

private:
    explicit FileUndo(QObject *parent = nullptr) : QObject(parent) {}
    struct Entry {
        Kind kind;
        QList<Step> steps;
    };
    static bool sameObject(const Step &step, bool checkContent);
    // false: a device involved is busy (nothing was started).
    bool startMoveBack(QWidget *parent, const QList<Step> &steps, QStringList *changedItems);

    QList<Entry> m_stack;
};
