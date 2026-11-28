#pragma once

/*
 * ROX-Filer2-QT - one process, many windows, like the GTK3 filer.
 *
 * RoxController owns every file-manager window of the process and executes
 * the GTK3 SOAP methods (remote.c rpc_*) for the command line, for requests
 * forwarded by another rox-filer2-qt process and for -R/--RPC.
 *
 * Opening a folder follows GTK3 filer_opendir() + the Modern option
 * "New Rox-Filer2 instances": New Window (default) or New Tab in the first
 * window. Requests with an explicit window ID keep their own window, and
 * the "New Window" menu command always opens a real window.
 */

#include "roxcli.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class MainWindow;

class RoxController final : public QObject
{
    Q_OBJECT
public:
    static RoxController *instance();

    struct Reply {
        QList<RoxCli::SoapResult> results;   // GTK3 SOAP replies (faults included)
        QStringList faults() const;
    };

    // Executes the requests in order. `restoreSession` is true only for the
    // implicit "open the current directory" of a process that has no window
    // yet: the first window then restores the last session instead.
    Reply execute(const QList<RoxRequest> &requests, bool restoreSession = false);

    // IPC handler: JSON request from another process -> JSON reply. Returns an
    // empty answer while quitting, so the other process serves it itself.
    QByteArray handleRemote(const QByteArray &payload);

    // Folder opened by ordinary navigation (New Window / New Tab option).
    MainWindow *openDir(const QString &path, const QString &windowClass = QString(),
                        const QString &windowId = QString());
    // "New Window" menu command: always a separate window.
    MainWindow *newWindow(const QString &path);

    QList<MainWindow *> windows() const;
    MainWindow *primaryWindow() const;

    void setUserMessage(const QString &message) { m_userMessage = message; }
    QString userMessage() const { return m_userMessage; }

    // Work started by a request that may outlive every window (an image
    // being mounted, an application chooser). The process does not quit
    // while something is pending.
    void beginPending();
    void endPending();

    // Quits when there are no windows and nothing pending (GTK3: the filer
    // exits when number_of_windows reaches 0). Must be called once after the
    // initial requests ran; afterwards it runs whenever a window closes.
    void quitIfIdle();
    bool quitting() const { return m_quitting; }

    // Called before quitting so new requests go to a fresh process.
    void setStopServing(std::function<void()> stop) { m_stopServing = std::move(stop); }

private:
    explicit RoxController(QObject *parent = nullptr);

    MainWindow *createWindow(const QStringList &paths);
    void track(MainWindow *window);
    void present(MainWindow *window);

    RoxCli::SoapResult runOne(const RoxRequest &request, bool restoreSession);
    void run(const QString &path);
    QString runUri(const QString &uri);
    void show(const QString &directory, const QString &leaf);
    void closeRecursive(const QString &path);
    void examine(const QString &path);
    void pairWindows(const QString &left, const QString &right);
    void warn(const QString &message);

    QList<QPointer<MainWindow>> m_windows;
    QHash<QString, QPointer<MainWindow>> m_ids;
    QString m_userMessage;
    int m_pending = 0;
    bool m_quitting = false;
    bool m_started = false;
    std::function<void()> m_stopServing;
};
