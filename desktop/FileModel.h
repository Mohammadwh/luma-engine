#pragma once

#include "ArchiveJob.h"
#include <QAbstractListModel>
#include <QCache>
#include <QColor>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <functional>

class QMimeData;

// Each visible row contains a group of icons/tiles, headings or one details item.
// Positions in every view refer to the same filtered, sorted list.
class FileModel final : public QAbstractListModel {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.luma.Drop1")
    Q_PROPERTY(QVariantList shelf READ shelf NOTIFY shelfChanged)
    Q_PROPERTY(QUrl directoryUrl READ directoryUrl NOTIFY locationChanged)
    Q_PROPERTY(QString path READ path NOTIFY locationChanged)
    Q_PROPERTY(QString name READ name NOTIFY locationChanged)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY breadcrumbsChanged)
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
    Q_PROPERTY(QStringList pinnedPlaces READ pinnedPlaces NOTIFY placesChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged)
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(QVariantList volumes READ volumes NOTIFY drivesChanged)
    Q_PROPERTY(bool thisPc READ thisPc NOTIFY locationChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(bool mounting READ mounting NOTIFY mountingChanged)
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY locationChanged)
    Q_PROPERTY(int currentTab READ currentTab NOTIFY locationChanged)
    Q_PROPERTY(bool canBack READ canBack NOTIFY locationChanged)
    Q_PROPERTY(bool canForward READ canForward NOTIFY locationChanged)
    Q_PROPERTY(bool showHidden READ showHidden NOTIFY viewChanged)
    Q_PROPERTY(bool tiles READ tiles NOTIFY viewChanged)
    Q_PROPERTY(int viewMode READ viewMode NOTIFY viewChanged)
    Q_PROPERTY(int sortColumn READ sortColumn NOTIFY viewChanged)
    Q_PROPERTY(bool descending READ descending NOTIFY viewChanged)
    Q_PROPERTY(int count READ count NOTIFY viewChanged)
    Q_PROPERTY(int tileCount READ tileCount NOTIFY viewChanged)
    Q_PROPERTY(ArchiveJob *archives READ archives CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool dragging READ dragging NOTIFY draggingChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
  public:
    explicit FileModel(QObject *parent = nullptr);
    ~FileModel() override;
    QVariantList shelf() const;
    Q_INVOKABLE void showDrop(const QList<QUrl> &urls);
    Q_INVOKABLE bool addToDrop(const QList<QUrl> &urls);
    Q_INVOKABLE void removeFromDrop(int position);
    Q_INVOKABLE void closeDrop();
    Q_INVOKABLE void copyDrop(const QUrl &folder);
    Q_INVOKABLE void dragDropItems(QObject *window, const QColor &panel, const QColor &tint);
    Q_INVOKABLE int peek(int index, bool textEnabled);
    QHash<int, QByteArray> roleNames() const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QString path() const;
    QUrl directoryUrl() const { return thisPc() ? QUrl() : QUrl::fromLocalFile(path()); }
    QString name() const;
    QVariantList breadcrumbs() const;
    QVariantList places() const;
    QStringList pinnedPlaces() const;
    bool canPaste() const;
    QVariantList drives() const;
    QVariantList volumes() const { return storage; }
    bool thisPc() const;
    bool scanning() const { return readingDrives; }
    bool mounting() const { return !mountDevice.isEmpty(); }
    Q_INVOKABLE void mountDrive(const QString &device);
    QVariantList tabs() const;
    int currentTab() const { return active; }
    bool canBack() const { return pages[active].position > 0; }
    bool canForward() const { return pages[active].position + 1 < pages[active].history.size(); }
    bool showHidden() const { return hidden; }
    bool tiles() const { return mode != Details; }
    int viewMode() const { return mode; }
    int sortColumn() const { return sortBy; }
    bool descending() const { return reverse; }
    int count() const { return visible.size(); }
    int tileCount() const { return folderCount; }
    bool busy() const { return working || archive.busy(); }
    ArchiveJob *archives() { return &archive; }
    Q_INVOKABLE QString archiveName(int index) const;
    Q_INVOKABLE bool prepareArchive(const QString &mode, const QVariantList &selection);
    Q_INVOKABLE void notice(const QString &message) { announce(message); }
    Q_INVOKABLE QVariantMap selectionProperties(const QVariantList &selection) const;
    Q_INVOKABLE bool createShortcut(int index);
    Q_INVOKABLE QList<QUrl> selectionUrls(const QVariantList &selection) const;
    Q_INVOKABLE bool transferTo(const QList<QUrl> &urls, const QUrl &folder, bool move);
    bool dragging() const { return !dragUrls.isEmpty(); }
    QString message() const { return status; }

    Q_INVOKABLE void newTab();
    Q_INVOKABLE bool openTab(const QString &directory);
    Q_INVOKABLE void duplicateTab(int number);
    Q_INVOKABLE void closeAdjacentTabs(int number, bool rightOnly);
    Q_INVOKABLE void togglePlace(const QString &directory);
    Q_INVOKABLE void closeTab(int number);
    Q_INVOKABLE void switchTab(int number);
    Q_INVOKABLE void step(int delta);
    Q_INVOKABLE void up();
    Q_INVOKABLE bool navigate(const QString &input);
    bool revealItems(const QStringList &paths, bool properties);
    Q_INVOKABLE bool submit(const QString &input);
    Q_INVOKABLE void openEntry(int index);
    Q_INVOKABLE bool newFolder(const QString &name);
    Q_INVOKABLE bool newFile(const QString &name);
    Q_INVOKABLE QVariantMap properties(int index) const;
    Q_INVOKABLE int previewText(int index);
    Q_INVOKABLE int folderPreview(int index, bool textEnabled);
    Q_INVOKABLE void cancelFolderPreview(int token);
    Q_INVOKABLE QVariantMap folderProperties(const QString &directory) const;
    Q_INVOKABLE void copyPath(const QString &path);
    Q_INVOKABLE void copySelection(const QVariantList &selection, bool pathsOnly);
    Q_INVOKABLE void cutSelection(const QVariantList &selection);
    Q_INVOKABLE bool paste(const QString &destination);
    Q_INVOKABLE QString entryName(int index) const;
    Q_INVOKABLE QString entryPath(int index) const;
    Q_INVOKABLE bool isFolder(int index) const;
    Q_INVOKABLE bool renameEntry(int index, const QString &name);
    Q_INVOKABLE bool trashSelection(const QVariantList &selection);
    Q_INVOKABLE void startDrag(const QVariantList &selection, QObject *sourceWindow,
                               const QColor &panel = QColor(Qt::darkGray), const QColor &tint = QColor(Qt::white));
    Q_INVOKABLE bool newWindow();
    Q_INVOKABLE bool newWindowAt(int index);
    Q_INVOKABLE bool openWindow(const QString &directory);
    Q_INVOKABLE QList<QUrl> decodeTransfer(const QString &text) const;
    Q_INVOKABLE int dragModifiers() const;
    Q_INVOKABLE bool sameVolume(const QList<QUrl> &urls, const QString &destination) const;
    Q_INVOKABLE bool dropUrls(const QList<QUrl> &urls, const QString &destination, bool move);
    Q_INVOKABLE bool terminal();
    Q_INVOKABLE bool terminalAt(const QString &directory);
    Q_INVOKABLE void setColumns(int columns);
    Q_INVOKABLE void sortOn(int column);
    Q_INVOKABLE void setSort(int column, bool descending);
    Q_INVOKABLE void setViewMode(int mode);
    Q_INVOKABLE void toggleTiles();
    Q_INVOKABLE void toggleHidden();
    Q_INVOKABLE void filter(const QString &text);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void holdDirectoryRefresh(bool hold);

  public slots:
    Q_SCRIPTABLE bool Collect(const QStringList &uris);

  signals:
    void presentDrop();
    void shelfChanged();
    void peekReady(int request, const QVariantMap &sample);
    void locationChanged();
    void drivesChanged();
    void breadcrumbsChanged();
    void scanningChanged();
    void mountingChanged();
    void itemsRequested(const QVariantList &positions, bool properties);
    void placesChanged();
    void clipboardChanged();
    void viewChanged();
    void messageChanged();
    void busyChanged();
    void draggingChanged();
    void previewReady(int request, const QVariantMap &sample);
    void folderPreviewReady(int token, const QVariantMap &sample);

  private:
    struct Tab {
        QStringList history;
        int position = 0;
        QString path() const { return history.at(position); }
    };
    enum Roles { Kind = Qt::UserRole + 1, Entries };
    // Modes 1 through 8 use Explorer's Ctrl+Shift+number mapping.
    enum View { Mixed, ExtraLarge, Large, Medium, Small, List, Details, Tiles, Content };
    QList<Tab> pages;
    int active = 0;
    int previewSerial = 0, peekSerial = 0;
    bool ownsDrop = false, shelfDrag = false;
    QList<QUrl> collected;
    void dragFiles(const QList<QUrl> &urls, QObject *window, const QColor &panel, const QColor &tint, bool copyOnly);
    int columns = 4, folderCount = 0, sortBy = 0;
    int mode = Mixed;
    bool hidden = false, reverse = false;
    QString query, status;
    QFileInfoList entries, visible;
    mutable QCache<int, QVariantMap> cells{256};
    struct FolderRequest {
        QString directory, file;
        bool textEnabled;
    };
    QHash<int, FolderRequest> folderRequests;
    QList<int> folderQueue;
    QSet<int> changedFolders;
    QFileSystemWatcher folderWatcher;
    QTimer folderDelay;
    int folderSerial = 0, folderWorkers = 0;
    void startFolderPreviews();
    QFileSystemWatcher watcher;
    QTimer debounce, toast, diskPoll;
    bool refreshHeld = false, refreshPending = false;
    QVariantList storage;
    bool readingDrives = false, scanAgain = false;
    QString mountDevice, pendingOpen;
    int locationSerial = 0;
    void readDrives();
    bool working = false;
    QList<QUrl> dragUrls;
    QPointer<QMimeData> cutData;
    ArchiveJob archive;
    bool runOperation(std::function<QString()> task, const QString &success,
                      QMimeData *consume = nullptr);
    int gridRows() const { return (folderCount + columns - 1) / columns; }
    QVariantMap cell(int position) const;
    void orderEntries();
    void rebuild();
    void announce(const QString &message);
    void entered();
};
