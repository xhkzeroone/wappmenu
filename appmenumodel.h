/*
    SPDX-FileCopyrightText: 2016 Chinmoy Ranjan Pradhan <chinmoyrp65@gmail.com>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include <KWindowSystem>
#include <QAbstractListModel>
#include <QAction>
#include <QPointer>
#include <QRect>
#include <QStringList>
#include <qqmlregistration.h>
#include <tasksmodel.h>

#include <Plasma/Containment>

class QMenu;
class QLineEdit;
class QModelIndex;
class QEvent;
class QDBusServiceWatcher;
class KDBusMenuImporter;

class AppMenuModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool menuAvailable READ menuAvailable WRITE setMenuAvailable NOTIFY menuAvailableChanged)
    Q_PROPERTY(bool visible READ visible NOTIFY visibleChanged)
    Q_PROPERTY(bool allScreens READ allScreens WRITE setallScreens NOTIFY allScreensChanged)
    // Row 0 is the application menu, as on macOS: the active app's name (drawn bold) with About,
    // the window commands and Close. Added for every active window, with a menu or not.
    Q_PROPERTY(bool hasAppMenu READ hasAppMenu NOTIFY hasAppMenuChanged)

    Q_PROPERTY(Plasma::Types::ItemStatus containmentStatus MEMBER m_containmentStatus NOTIFY containmentStatusChanged)
    Q_PROPERTY(QRect screenGeometry READ screenGeometry WRITE setScreenGeometry NOTIFY screenGeometryChanged)

public:
    explicit AppMenuModel(QObject *parent = nullptr);
    ~AppMenuModel() override;

    enum AppMenuRole {
        MenuRole = Qt::UserRole + 1, // TODO this should be Qt::DisplayRole
        ActionRole,
    };

    QVariant data(const QModelIndex &index, int role) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QHash<int, QByteArray> roleNames() const override;

    void updateApplicationMenu(const QString &serviceName, const QString &menuObjectPath);

    bool menuAvailable() const;
    void setMenuAvailable(bool set);

    bool allScreens() const;
    void setallScreens(bool allScreens);

    bool visible() const;
    bool hasAppMenu() const;

    QRect screenGeometry() const;
    void setScreenGeometry(QRect geometry);
    QList<QAction *> flatActionList();

    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    void requestActivateIndex(int index);
    void bringToFocus(int index);

private Q_SLOTS:
    void onActiveWindowChanged();
    void setVisible(bool visible);
    void update();

Q_SIGNALS:
    void allScreensChanged();
    void menuAvailableChanged();
    void modelNeedsUpdate();
    void containmentStatusChanged();
    void screenGeometryChanged();
    void visibleChanged();
    void hasAppMenuChanged();
    // The active window changed (another app, or none): the widget hides its menus until the
    // new ones are in place.
    void switching();

private:
    bool m_menuAvailable;
    bool m_allScreens = true;
    bool m_updatePending = false;
    bool m_visible = true;

    Plasma::Types::ItemStatus m_containmentStatus = Plasma::Types::PassiveStatus;
    TaskManager::TasksModel *m_tasksModel;

    std::unique_ptr<QMenu> m_searchMenu;
    QPointer<QMenu> m_menu;
    QPointer<QAction> m_searchAction;
    QPointer<QLineEdit> m_searchBar;
    QList<QAction *> m_currentSearchActions;

    void removeSearchActionsFromMenu();
    void insertSearchActionsIntoMenu(const QString &filter = QString());

    QDBusServiceWatcher *m_serviceWatcher;
    // Whether the menu for when no window is active can be read
    bool m_fallbackAvailable = false;
    QString m_serviceName;

    // The application menu (row 0, see hasAppMenu)
    int appRows() const;
    bool showingFallback() const;
    void updateAppMenu();
    void takeMenuOwnerWithoutMenu();
    void refreshAppActions();
    QAction *findAboutAction() const;
    QString appName() const;
    QMenu *m_appMenu;
    QAction *m_aboutAction;
    QAction *m_minimizeAction;
    QAction *m_maximizeAction;
    QAction *m_keepAboveAction;
    QAction *m_closeAction;
    QPointer<QAction> m_aboutTarget;
    QPersistentModelIndex m_activeTask;
    // whose menu m_menu is, taken when it comes in: the name and the window commands change with
    // the menu, never before it (switching to the desktop showed the new name over the old menus)
    QString m_menuAppName;
    QPersistentModelIndex m_menuTask;
    // the active window when switching() was last emitted
    QPersistentModelIndex m_switchedTo;
    bool m_switchedOnce = false;
    bool m_hasAppMenu = false;
    QString m_menuObjectPath;

    std::unique_ptr<KDBusMenuImporter> m_importer;
};
