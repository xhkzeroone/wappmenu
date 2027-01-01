/*
    SPDX-FileCopyrightText: 2016 Kai Uwe Broulik <kde@privat.broulik.de>
    SPDX-FileCopyrightText: 2016 Chinmoy Ranjan Pradhan <chinmoyrp65@gmail.com>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "appmenumodel.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QMenu>
#include <QRegularExpression>
#include <QStandardPaths>

#include <KDesktopFile>
#include <QWindow>

// Includes for the menu search.
#include <KLocalizedString>
#include <QLineEdit>
#include <QListView>
#include <QWidgetAction>
#include <algorithm>

#include <abstracttasksmodel.h>
#include <dbusmenuimporter.h>

namespace
{
// The menu shown when no window is active: `fexplorer --desktop-menu` (src/desktopmenu.rs)
const QString s_fallbackService = QStringLiteral("io.github.xhkzeroone.fexplorer.DesktopMenu");
const QString s_fallbackPath = QStringLiteral("/MenuBar");
// The strings of the application menu are not in the catalog of Plasma's widget: they have their
// own (po/), the rest keeps using Plasma's translations
constexpr const char *s_domain = "wappmenu";
}

class KDBusMenuImporter : public DBusMenuImporter
{
public:
    KDBusMenuImporter(const QString &service, const QString &path)
        : DBusMenuImporter(service, path)
    {
    }

protected:
    QIcon iconForName(const QString &name) override
    {
        return QIcon::fromTheme(name);
    }
};

AppMenuModel::AppMenuModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_tasksModel(new TaskManager::TasksModel(this))
    , m_serviceWatcher(new QDBusServiceWatcher(this))
{
    m_appMenu = new QMenu;
    m_aboutAction = m_appMenu->addAction(QIcon::fromTheme(QStringLiteral("help-about")), QString());
    connect(m_aboutAction, &QAction::triggered, this, [this] {
        if (m_aboutTarget) {
            m_aboutTarget->trigger();
        }
    });
    m_appMenu->addSeparator();
    m_minimizeAction = m_appMenu->addAction(QIcon::fromTheme(QStringLiteral("window-minimize")), i18ndc(s_domain, "@action:inmenu", "Minimize"));
    connect(m_minimizeAction, &QAction::triggered, this, [this] {
        if (m_activeTask.isValid()) {
            m_tasksModel->requestToggleMinimized(m_activeTask);
        }
    });
    m_maximizeAction = m_appMenu->addAction(QString());
    connect(m_maximizeAction, &QAction::triggered, this, [this] {
        if (m_activeTask.isValid()) {
            m_tasksModel->requestToggleMaximized(m_activeTask);
        }
    });
    m_keepAboveAction = m_appMenu->addAction(QIcon::fromTheme(QStringLiteral("window-keep-above")), i18ndc(s_domain, "@action:inmenu", "Keep Above Others"));
    m_keepAboveAction->setCheckable(true);
    connect(m_keepAboveAction, &QAction::triggered, this, [this] {
        if (m_activeTask.isValid()) {
            m_tasksModel->requestToggleKeepAbove(m_activeTask);
        }
    });
    m_appMenu->addSeparator();
    m_closeAction = m_appMenu->addAction(QIcon::fromTheme(QStringLiteral("window-close")), i18ndc(s_domain, "@action:inmenu", "Close Window"));
    connect(m_closeAction, &QAction::triggered, this, [this] {
        if (m_activeTask.isValid()) {
            m_tasksModel->requestClose(m_activeTask);
        }
    });
    // the name of row 0
    connect(m_appMenu->menuAction(), &QAction::changed, this, [this] {
        if (m_hasAppMenu) {
            Q_EMIT dataChanged(index(0, 0), index(0, 0));
        }
    });

    m_tasksModel->setFilterByScreen(!m_allScreens);
    connect(m_tasksModel, &TaskManager::TasksModel::activeTaskChanged, this, &AppMenuModel::onActiveWindowChanged);
    connect(m_tasksModel,
            &TaskManager::TasksModel::dataChanged,
            [this](const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles = QList<int>()) {
                Q_UNUSED(topLeft)
                Q_UNUSED(bottomRight)
                if (roles.contains(TaskManager::AbstractTasksModel::ApplicationMenuObjectPath)
                    || roles.contains(TaskManager::AbstractTasksModel::ApplicationMenuServiceName) || roles.isEmpty()) {
                    onActiveWindowChanged();
                }
                refreshAppActions();
            });
    connect(m_tasksModel, &TaskManager::TasksModel::activityChanged, this, &AppMenuModel::onActiveWindowChanged);
    connect(m_tasksModel, &TaskManager::TasksModel::virtualDesktopChanged, this, &AppMenuModel::onActiveWindowChanged);
    connect(m_tasksModel, &TaskManager::TasksModel::countChanged, this, &AppMenuModel::onActiveWindowChanged);
    connect(m_tasksModel, &TaskManager::TasksModel::screenGeometryChanged, this, &AppMenuModel::screenGeometryChanged);

    connect(this, &AppMenuModel::modelNeedsUpdate, this, [this] {
        if (!m_updatePending) {
            m_updatePending = true;
            QMetaObject::invokeMethod(this, "update", Qt::QueuedConnection);
        }
    });

    auto *fallbackWatcher = new QDBusServiceWatcher(s_fallbackService, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(fallbackWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &newOwner) {
        m_fallbackAvailable = !newOwner.isEmpty();
        if (m_serviceName == s_fallbackService) {
            // the importer belongs to the previous owner
            updateApplicationMenu(QString(), QString());
        }
        onActiveWindowChanged();
    });
    m_fallbackAvailable = QDBusConnection::sessionBus().interface()->isServiceRegistered(s_fallbackService);

    onActiveWindowChanged();

    m_serviceWatcher->setConnection(QDBusConnection::sessionBus());
    // if our current DBus connection gets lost, close the menu
    // we'll select the new menu when the focus changes
    connect(m_serviceWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &serviceName) {
        if (serviceName == m_serviceName) {
            setMenuAvailable(false);
            Q_EMIT modelNeedsUpdate();
        }
    });

    // X11 has funky menu behaviour that prevents this from working properly.
    if (KWindowSystem::isPlatformWayland()) {
        m_searchAction = new QAction(this);
        m_searchAction->setText(i18n("Search"));
        m_searchAction->setObjectName(QStringLiteral("appmenu"));

        m_searchMenu.reset(new QMenu);
        auto searchAction = new QWidgetAction(this);
        m_searchBar = new QLineEdit;
        m_searchBar->setClearButtonEnabled(true);
        m_searchBar->setPlaceholderText(i18n("Search…"));
        m_searchBar->setMinimumWidth(200);
        m_searchBar->setContentsMargins(4, 4, 4, 4);
        m_searchBar->installEventFilter(this);
        connect(m_tasksModel, &TaskManager::TasksModel::activeTaskChanged, m_searchBar, [this]() {
            m_searchBar->setText(QString());
        });
        connect(m_searchBar, &QLineEdit::textChanged, this, [this]() mutable {
            insertSearchActionsIntoMenu(m_searchBar->text());
        });
        connect(m_searchBar, &QLineEdit::returnPressed, this, [this]() mutable {
            if (!m_currentSearchActions.empty()) {
                m_currentSearchActions.constFirst()->trigger();
            }
        });
        connect(this, &AppMenuModel::modelNeedsUpdate, m_searchBar, [this]() mutable {
            insertSearchActionsIntoMenu(m_searchBar->text());
        });

        searchAction->setDefaultWidget(m_searchBar);
        m_searchMenu->addAction(searchAction);
        m_searchMenu->addSeparator();
        m_searchAction->setMenu(m_searchMenu.get());
    }
}

AppMenuModel::~AppMenuModel()
{
    delete m_appMenu;
}

bool AppMenuModel::menuAvailable() const
{
    return m_menuAvailable;
}

void AppMenuModel::setMenuAvailable(bool set)
{
    if (m_menuAvailable != set) {
        m_menuAvailable = set;
        setVisible(true);
        Q_EMIT menuAvailableChanged();
    }
}

bool AppMenuModel::allScreens() const
{
    return m_allScreens;
}

void AppMenuModel::setallScreens(bool allScreens)
{
    if (m_allScreens == allScreens) {
        return;
    }

    m_allScreens = allScreens;
    m_tasksModel->setFilterByScreen(!m_allScreens);
    Q_EMIT allScreensChanged();
}

bool AppMenuModel::visible() const
{
    return m_visible;
}

void AppMenuModel::setVisible(bool visible)
{
    if (m_visible != visible) {
        m_visible = visible;
        Q_EMIT visibleChanged();
    }
}

QRect AppMenuModel::screenGeometry() const
{
    return m_tasksModel->screenGeometry();
}

void AppMenuModel::setScreenGeometry(QRect geometry)
{
    m_tasksModel->setScreenGeometry(geometry);
}

int AppMenuModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    if (!m_menuAvailable || !m_menu) {
        // an app with no menu still has its name, with the window commands
        return appRows();
    }

    return appRows() + m_menu->actions().count() + (m_searchAction ? 1 : 0);
}

// The menu shown is the one for when no window is active
bool AppMenuModel::showingFallback() const
{
    return m_serviceName == s_fallbackService;
}

int AppMenuModel::appRows() const
{
    return m_hasAppMenu ? 1 : 0;
}

bool AppMenuModel::hasAppMenu() const
{
    return m_hasAppMenu;
}

// The app's name, made short for the panel: "Kate (Advanced Text Editor)" and "Foo — Bar" are
// cut at the bracket or dash; what is still too long is elided by the button.
static QString shortAppName(const QString &name)
{
    static const QRegularExpression brackets(QStringLiteral("\\s*[(\\[][^)\\]]*[)\\]]"));
    static const QRegularExpression tail(QStringLiteral("\\s+[-\\x{2013}\\x{2014}|]\\s+.*$|:\\s+.*$"));
    QString s = name;
    s.remove(brackets);
    s.remove(tail);
    s = s.trimmed();
    return s.isEmpty() ? name.trimmed() : s;
}

QString AppMenuModel::appName() const
{
    if (showingFallback()) {
        // the menu for when no window is active is File Explorer's, as macOS shows Finder's
        static QString fallbackName;
        if (fallbackName.isEmpty()) {
            const QString path = QStandardPaths::locate(QStandardPaths::ApplicationsLocation, QStringLiteral("fexplorer.desktop"));
            fallbackName = path.isEmpty() ? QStringLiteral("File Explorer") : KDesktopFile(path).readName();
        }
        return fallbackName;
    }
    const QModelIndex task = m_tasksModel->activeTask();
    if (!task.isValid()) {
        return {};
    }
    QString name = task.data(TaskManager::AbstractTasksModel::AppName).toString();
    if (name.isEmpty()) {
        name = task.data(TaskManager::AbstractTasksModel::AppId).toString();
    }
    return name;
}

// The app's own About item (Help → About …), to open it from the application menu.
QAction *AppMenuModel::findAboutAction() const
{
    if (!m_menu) {
        return nullptr;
    }
    const auto actions = m_menu->findChildren<QAction *>();
    QAction *byText = nullptr;
    for (QAction *a : actions) {
        if (a->menu() || a->isSeparator()) {
            continue;
        }
        if (a->property("_dbusmenu_icon_name").toString() == QLatin1String("help-about")) {
            return a;
        }
        QString text = a->text();
        text.remove(QLatin1Char('&'));
        if (!byText && text.startsWith(QLatin1String("About "), Qt::CaseInsensitive)) {
            byText = a;
        }
    }
    return byText;
}

// Called within a model reset: whether row 0 is there may change.
void AppMenuModel::updateAppMenu()
{
    const QString name = m_menuAppName;
    m_aboutTarget = findAboutAction();
    // with no window (the desktop) only About is left: no About, no menu. An app with no menu of
    // its own still gets its name and the window commands, as on macOS.
    const bool window = m_menuTask.isValid();
    const bool menu = m_menuAvailable && m_menu && !m_menu->actions().isEmpty();
    m_hasAppMenu = !name.isEmpty() && (window || (menu && m_aboutTarget));
    QString title = shortAppName(name);
    title.replace(QLatin1Char('&'), QStringLiteral("&&"));
    m_appMenu->menuAction()->setText(title);
    m_appMenu->menuAction()->setToolTip(name);
    m_aboutAction->setText(i18ndc(s_domain, "@action:inmenu %1 is an application name", "About %1", name));
    refreshAppActions();
}

void AppMenuModel::refreshAppActions()
{
    m_aboutAction->setVisible(m_aboutTarget);
    const QModelIndex task = m_menuTask;
    m_activeTask = task;
    const auto is = [&task](int role) {
        return task.isValid() && task.data(role).toBool();
    };
    m_minimizeAction->setVisible(is(TaskManager::AbstractTasksModel::IsMinimizable));
    m_maximizeAction->setVisible(is(TaskManager::AbstractTasksModel::IsMaximizable));
    const bool maximized = is(TaskManager::AbstractTasksModel::IsMaximized);
    m_maximizeAction->setText(maximized ? i18ndc(s_domain, "@action:inmenu", "Restore") : i18ndc(s_domain, "@action:inmenu", "Maximize"));
    m_maximizeAction->setIcon(QIcon::fromTheme(maximized ? QStringLiteral("window-restore") : QStringLiteral("window-maximize")));
    m_keepAboveAction->setVisible(task.isValid());
    m_keepAboveAction->setChecked(is(TaskManager::AbstractTasksModel::IsKeepAbove));
    m_closeAction->setVisible(is(TaskManager::AbstractTasksModel::IsClosable));
}

void AppMenuModel::removeSearchActionsFromMenu()
{
    for (auto action : std::as_const(m_currentSearchActions)) {
        m_searchAction->menu()->removeAction(action);
    }
    m_currentSearchActions = QList<QAction *>();
}

void AppMenuModel::insertSearchActionsIntoMenu(const QString &filter)
{
    removeSearchActionsFromMenu();
    if (filter.isEmpty()) {
        return;
    }
    const auto actions = flatActionList();
    for (const auto &action : actions) {
        if (action->text().contains(filter, Qt::CaseInsensitive)) {
            m_searchAction->menu()->addAction(action);
            m_currentSearchActions << action;
        }
    }
}

void AppMenuModel::update()
{
    const bool hadAppMenu = m_hasAppMenu;
    beginResetModel();
    updateAppMenu();
    endResetModel();
    m_updatePending = false;
    if (m_hasAppMenu != hadAppMenu) {
        Q_EMIT hasAppMenuChanged();
    }
}

// The active window has no menu: the application menu is its own.
void AppMenuModel::takeMenuOwnerWithoutMenu()
{
    const QModelIndex task = m_tasksModel->activeTask();
    m_menuTask = task;
    m_menuAppName = task.isValid() ? appName() : QString();
    Q_EMIT modelNeedsUpdate();
}

void AppMenuModel::onActiveWindowChanged()
{
    // Do not change active window when panel gets focus
    // See ShellCorona::init() in shell/shellcorona.cpp
    if (m_containmentStatus == Plasma::Types::AcceptingInputStatus) {
        return;
    }

    const QModelIndex activeTaskIndex = m_tasksModel->activeTask();
    // only a real change of the active window (not a window opened behind it, a new title…)
    if (m_switchedOnce && activeTaskIndex != m_switchedTo) {
        Q_EMIT switching();
    }
    m_switchedOnce = true;
    m_switchedTo = activeTaskIndex;

    if (!activeTaskIndex.isValid() && m_fallbackAvailable) {
        updateApplicationMenu(s_fallbackService, s_fallbackPath);
        return;
    }
    const QString objectPath = m_tasksModel->data(activeTaskIndex, TaskManager::AbstractTasksModel::ApplicationMenuObjectPath).toString();
    const QString serviceName = m_tasksModel->data(activeTaskIndex, TaskManager::AbstractTasksModel::ApplicationMenuServiceName).toString();
    updateApplicationMenu(serviceName, objectPath);
}

QHash<int, QByteArray> AppMenuModel::roleNames() const
{
    QHash<int, QByteArray> roleNames;
    roleNames[MenuRole] = QByteArrayLiteral("activeMenu");
    roleNames[ActionRole] = QByteArrayLiteral("activeActions");
    return roleNames;
}

QList<QAction *> AppMenuModel::flatActionList()
{
    QList<QAction *> ret;
    if (!m_menuAvailable || !m_menu) {
        return ret;
    }
    const auto actions = m_menu->findChildren<QAction *>();
    for (auto &action : actions) {
        if (action->menu() == nullptr) {
            ret << action;
        }
    }
    return ret;
}

bool AppMenuModel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_searchBar.get() && event->type() == QEvent::Show) {
        m_searchBar->setFocus(Qt::PopupFocusReason);
        m_searchBar->selectAll();
    }
    return QAbstractListModel::eventFilter(watched, event);
}

QVariant AppMenuModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) {
        if (!m_menuAvailable || !m_menu) {
            return {};
        }
        if (role == MenuRole) {
            return QString();
        } else if (role == ActionRole) {
            return QVariant::fromValue(m_menu->menuAction());
        }
    }

    if (m_hasAppMenu && index.row() == 0) {
        if (role == MenuRole) {
            return m_appMenu->menuAction()->text();
        } else if (role == ActionRole) {
            return QVariant::fromValue(m_appMenu->menuAction());
        }
        return {};
    }

    if (!m_menuAvailable || !m_menu) {
        return {};
    }

    const auto actions = m_menu->actions();
    const int row = index.row() - appRows();
    if (row == actions.count() && m_searchAction) {
        if (role == MenuRole) {
            return m_searchAction->text();
        } else if (role == ActionRole) {
            return QVariant::fromValue(m_searchAction.data());
        }
    }
    if (row >= actions.count()) {
        return {};
    }

    if (role == MenuRole) { // TODO this should be Qt::DisplayRole
        return actions.at(row)->text();
    } else if (role == ActionRole) {
        return QVariant::fromValue(actions.at(row));
    }

    return {};
}

void AppMenuModel::updateApplicationMenu(const QString &serviceName, const QString &menuObjectPath)
{
    if (m_serviceName == serviceName && m_menuObjectPath == menuObjectPath) {
        if (m_importer) {
            QMetaObject::invokeMethod(m_importer.get(), "updateMenu", Qt::QueuedConnection);
        } else if (m_tasksModel->activeTask() != m_menuTask) {
            // from one app with no menu to another
            takeMenuOwnerWithoutMenu();
        }
        return;
    }

    if (serviceName.isEmpty() || menuObjectPath.isEmpty()) {
        setMenuAvailable(false);
        setVisible(true);

        m_serviceName = QString();
        m_menuObjectPath = QString();
        m_serviceWatcher->setWatchedServices({});
        m_importer.reset();
        takeMenuOwnerWithoutMenu();
    } else {
        m_serviceName = serviceName;
        m_menuObjectPath = menuObjectPath;
        m_serviceWatcher->setWatchedServices(QStringList({m_serviceName}));

        m_importer = std::make_unique<KDBusMenuImporter>(serviceName, menuObjectPath);
        QMetaObject::invokeMethod(m_importer.get(), "updateMenu", Qt::QueuedConnection);

        connect(m_importer.get(), &DBusMenuImporter::menuUpdated, this, [=, this](QMenu *menu) {
            m_menu = m_importer->menu();
            if (m_menu.isNull()) {
                return;
            }
            if (menu != m_menu) {
                // a submenu came in (Help → About…): the application menu may now have its About
                if (findAboutAction() != m_aboutTarget) {
                    Q_EMIT modelNeedsUpdate();
                }
                return;
            }

            if (m_menu->isEmpty()) {
                // naughty apps may pretend to have a menu but then don't actually give us one.
                // let's disable it in that case, keeping the app's name
                setMenuAvailable(false);
                m_menuAppName = appName();
                m_menuTask = showingFallback() ? QModelIndex() : m_tasksModel->activeTask();
                Q_EMIT modelNeedsUpdate();
                return;
            } else {
                // if it somehow comes later, make it available again
                setMenuAvailable(true);
            }

            // the application menu names the app this menu is from
            m_menuAppName = appName();
            m_menuTask = showingFallback() ? QModelIndex() : m_tasksModel->activeTask();

            // cache first layer of sub menus, which we'll be popping up
            const auto actions = m_menu->actions();
            for (QAction *a : actions) {
                // signal dataChanged when the action changes
                connect(a, &QAction::changed, this, [this, a] {
                    if (m_menuAvailable && m_menu) {
                        const int actionIdx = m_menu->actions().indexOf(a);
                        if (actionIdx > -1) {
                            const QModelIndex modelIdx = index(appRows() + actionIdx, 0);
                            Q_EMIT dataChanged(modelIdx, modelIdx);
                        }
                    }
                });

                connect(a, &QAction::destroyed, this, &AppMenuModel::modelNeedsUpdate);

                if (a->menu()) {
                    m_importer->updateMenu(a->menu());
                }
            }

            setMenuAvailable(true);
            Q_EMIT modelNeedsUpdate();
        });

        connect(m_importer.get(), &DBusMenuImporter::actionActivationRequested, this, [this](QAction *action) {
            // TODO submenus
            if (!m_menuAvailable || !m_menu) {
                return;
            }

            const auto actions = m_menu->actions();
            auto it = std::ranges::find(actions, action);
            if (it != actions.end()) {
                Q_EMIT requestActivateIndex(appRows() + (it - actions.begin()));
            }
        });

        setMenuAvailable(true);
        setVisible(true);

        Q_EMIT modelNeedsUpdate();
    }
}

#include "moc_appmenumodel.cpp"
