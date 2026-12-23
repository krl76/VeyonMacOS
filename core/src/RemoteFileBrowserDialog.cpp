// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStyle>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include "RemoteFileBrowserDialog.h"
#include "RemoteFileSystemModel.h"
#include "VeyonCore.h"

RemoteFileBrowserDialog::RemoteFileBrowserDialog(const ComputerControlInterfaceList& interfaces,
												 Mode mode,
												 const QString& initialPath,
												 QWidget* parent) :
	QDialog(parent),
	m_interfaces(interfaces),
	m_mode(mode),
	m_initialPath(initialPath),
	m_client(new RemoteFileSystemClient({}, this)),
	m_model(new RemoteFileSystemModel(m_client, this)),
	m_proxyModel(new QSortFilterProxyModel(this))
{
	setupUi();

	m_proxyModel->setSourceModel(m_model);
	m_proxyModel->setFilterCaseSensitivity(Qt::CaseInsensitive);
	m_proxyModel->setFilterKeyColumn(RemoteFileSystemModel::NameColumn);
	m_proxyModel->setRecursiveFilteringEnabled(true);
	m_treeView->setModel(m_proxyModel);
	m_treeView->setColumnWidth(RemoteFileSystemModel::NameColumn, 320);
	m_treeView->setColumnWidth(RemoteFileSystemModel::SizeColumn, 90);
	m_treeView->setColumnWidth(RemoteFileSystemModel::TypeColumn, 110);

	if (m_mode == Mode::SelectDirectory)
	{
		m_model->setDirectoriesOnly(false);
	}

	connect(m_client, &RemoteFileSystemClient::standardPathsReceived,
			this, [this](QUuid, const RemoteFileSystem::StandardPaths& paths) {
				m_standardPaths = paths;
				updateSidebar();
				if (m_initialNavigationDone == false)
				{
					m_initialNavigationDone = true;
					QString target = m_initialPath.trimmed();
					if (target.isEmpty())
					{
						target = (m_mode == Mode::SelectApplication && paths.applications.isEmpty() == false)
									 ? paths.applications
									 : paths.home;
					}
					navigateTo(target);
				}
			});

	connect(m_client, &RemoteFileSystemClient::operationFinished,
			this, [this](QUuid, RemoteFileSystem::Command cmd, bool success, const QString& path, const QString& error) {
				if (cmd == RemoteFileSystem::Command::CreateDirectory)
				{
					if (success)
					{
						hideErrorBanner();
						m_model->refresh();
					}
					else
					{
						showErrorBanner(error.isEmpty() ? tr("Could not create folder.") : error);
					}
				}
				else if (cmd == RemoteFileSystem::Command::GetStandardPaths && success == false)
				{
					showErrorBanner(error);
				}
				Q_UNUSED(path)
			});

	connect(m_model, &RemoteFileSystemModel::rootPathChanged, this, [this](const QString& resolvedPath) {
		hideErrorBanner();
		updateBreadcrumbs(resolvedPath);
		updateSelectionState();
	});

	connect(m_model, &RemoteFileSystemModel::loadingChanged, this, [this](bool loading) {
		m_statusLabel->setText(loading ? tr("Loading...") : tr("Ready"));
	});

	connect(m_model, &RemoteFileSystemModel::errorOccurred,
			this, [this](RemoteFileSystem::ErrorCode, const QString& msg) {
				showErrorBanner(msg);
			});

	connect(m_treeView->selectionModel(), &QItemSelectionModel::selectionChanged,
			this, &RemoteFileBrowserDialog::updateSelectionState);

	connect(m_treeView, &QTreeView::doubleClicked, this, [this](const QModelIndex& proxyIdx) {
		const auto srcIdx = m_proxyModel->mapToSource(proxyIdx);
		const auto entry = m_model->entryForIndex(srcIdx);
		if (entry.isNavigableFolder())
		{
			navigateTo(entry.path);
		}
		else if (m_mode == Mode::SelectFiles || m_mode == Mode::SelectApplication)
		{
			updateSelectionState();
			if (m_okButton->isEnabled())
			{
				accept();
			}
		}
	});

	if (m_interfaces.isEmpty() == false)
	{
		// Prefer the first connected computer with a logged-in user instead of blindly using index 0
		int initialIndex = 0;
		for (int i = 0; i < m_interfaces.size(); ++i)
		{
			const auto& cci = m_interfaces.at(i);
			if (cci && cci->state() == ComputerControlInterface::State::Connected &&
				cci->userLoginName().isEmpty() == false)
			{
				initialIndex = i;
				break;
			}
		}
		if (m_computerCombo)
		{
			QSignalBlocker blocker(m_computerCombo);
			m_computerCombo->setCurrentIndex(initialIndex);
		}
		connectToComputer(initialIndex);
	}
	else
	{
		showErrorBanner(tr("No connected remote computers available."));
	}
}



RemoteFileBrowserDialog::~RemoteFileBrowserDialog() = default;



QString RemoteFileBrowserDialog::selectedDirectory() const
{
	return m_selectedDirectory;
}



QStringList RemoteFileBrowserDialog::selectedFilePaths() const
{
	return m_selectedFilePaths;
}



QStringList RemoteFileBrowserDialog::selectedFileNames() const
{
	return m_selectedFileNames;
}



QString RemoteFileBrowserDialog::selectedApplicationPath() const
{
	return m_selectedAppPath;
}



void RemoteFileBrowserDialog::setupUi()
{
	switch (m_mode)
	{
	case Mode::SelectDirectory:
		setWindowTitle(tr("Browse remote folder"));
		break;
	case Mode::SelectFiles:
		setWindowTitle(tr("Browse remote files or folder"));
		break;
	case Mode::SelectApplication:
		setWindowTitle(tr("Select remote application"));
		break;
	}

	resize(860, 560);

	const QString darkSuffix = VeyonCore::useDarkMode() ? QStringLiteral("-dark") : QString();

	auto* rootLayout = new QVBoxLayout(this);
	rootLayout->setContentsMargins(12, 12, 12, 12);
	rootLayout->setSpacing(8);

	// Reference computer selector when multiple computers are targeted
	if (m_interfaces.size() > 1)
	{
		auto* compRow = new QHBoxLayout();
		compRow->addWidget(new QLabel(tr("Browse computer:"), this));
		m_computerCombo = new QComboBox(this);
		for (const auto& cci : m_interfaces)
		{
			QString label = cci->computer().displayName();
			if (cci->userLoginName().isEmpty() == false)
			{
				label += QStringLiteral(" (%1)").arg(cci->userLoginName());
			}
			m_computerCombo->addItem(label);
		}
		connect(m_computerCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
				this, &RemoteFileBrowserDialog::connectToComputer);
		compRow->addWidget(m_computerCombo, 1);
		rootLayout->addLayout(compRow);
	}

	// Toolbar row: Up, Refresh, New Folder, Show Hidden, Filter
	auto* toolbarRow = new QHBoxLayout();
	toolbarRow->setSpacing(6);

	m_upButton = new QToolButton(this);
	m_upButton->setIcon(QIcon(QStringLiteral(":/core/go-up%1.png").arg(darkSuffix)));
	m_upButton->setToolTip(tr("Parent folder"));
	connect(m_upButton, &QToolButton::clicked, this, &RemoteFileBrowserDialog::navigateUp);
	toolbarRow->addWidget(m_upButton);

	m_refreshButton = new QToolButton(this);
	m_refreshButton->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
	m_refreshButton->setToolTip(tr("Refresh"));
	connect(m_refreshButton, &QToolButton::clicked, this, [this]() {
		m_model->refresh();
	});
	toolbarRow->addWidget(m_refreshButton);

	m_newFolderButton = new QToolButton(this);
	m_newFolderButton->setIcon(QIcon(QStringLiteral(":/core/list-add.png")));
	m_newFolderButton->setText(tr("New folder"));
	m_newFolderButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_newFolderButton->setToolTip(tr("Create a new folder on the remote computer"));
	connect(m_newFolderButton, &QToolButton::clicked, this, &RemoteFileBrowserDialog::createNewFolder);
	toolbarRow->addWidget(m_newFolderButton);

	m_showHiddenCheck = new QCheckBox(tr("Hidden"), this);
	connect(m_showHiddenCheck, &QCheckBox::toggled, this, [this](bool checked) {
		m_model->setShowHidden(checked);
	});
	toolbarRow->addWidget(m_showHiddenCheck);

	toolbarRow->addStretch(1);

	m_filterEdit = new QLineEdit(this);
	m_filterEdit->setPlaceholderText(tr("Filter by name..."));
	m_filterEdit->setClearButtonEnabled(true);
	m_filterEdit->setMaximumWidth(240);
	connect(m_filterEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
		m_proxyModel->setFilterFixedString(text);
	});
	toolbarRow->addWidget(m_filterEdit);

	rootLayout->addLayout(toolbarRow);

	// Breadcrumb bar
	m_breadcrumbContainer = new QWidget(this);
	m_breadcrumbLayout = new QHBoxLayout(m_breadcrumbContainer);
	m_breadcrumbLayout->setContentsMargins(2, 2, 2, 2);
	m_breadcrumbLayout->setSpacing(2);
	m_breadcrumbLayout->addStretch(1);
	rootLayout->addWidget(m_breadcrumbContainer);

	// Error / TCC banner
	m_errorBanner = new QLabel(this);
	m_errorBanner->setWordWrap(true);
	m_errorBanner->setVisible(false);
	m_errorBanner->setStyleSheet(
		QStringLiteral("QLabel { background-color: rgba(220, 53, 69, 0.15); border: 1px solid rgba(220, 53, 69, 0.45); "
					   "border-radius: 6px; padding: 6px 10px; }"));
	rootLayout->addWidget(m_errorBanner);

	// Main splitter: Sidebar + TreeView
	auto* splitter = new QSplitter(Qt::Horizontal, this);

	m_sidebar = new QListWidget(splitter);
	m_sidebar->setMinimumWidth(145);
	m_sidebar->setMaximumWidth(210);
	m_sidebar->setIconSize(QSize(16, 16));
	connect(m_sidebar, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
		if (item)
		{
			const auto path = item->data(Qt::UserRole).toString();
			if (path.isEmpty() == false)
			{
				navigateTo(path);
			}
		}
	});

	m_treeView = new QTreeView(splitter);
	m_treeView->setAlternatingRowColors(true);
	m_treeView->setSortingEnabled(true);
	m_treeView->sortByColumn(RemoteFileSystemModel::NameColumn, Qt::AscendingOrder);
	m_treeView->setUniformRowHeights(true);
	m_treeView->setExpandsOnDoubleClick(false);
	m_treeView->setSelectionMode(m_mode == Mode::SelectFiles
									 ? QAbstractItemView::ExtendedSelection
									 : QAbstractItemView::SingleSelection);
	m_treeView->header()->setStretchLastSection(true);

	splitter->addWidget(m_sidebar);
	splitter->addWidget(m_treeView);
	splitter->setStretchFactor(0, 0);
	splitter->setStretchFactor(1, 1);
	rootLayout->addWidget(splitter, 1);

	// Relative path checkbox for multi-computer targeting
	if (m_interfaces.size() > 1 && m_mode != Mode::SelectApplication)
	{
		m_relativeToHomeCheck = new QCheckBox(
			tr("Use path relative to user's Home folder (recommended for multiple computers)"), this);
		m_relativeToHomeCheck->setChecked(true);
		rootLayout->addWidget(m_relativeToHomeCheck);
	}

	// Bottom row: status + buttons
	auto* bottomRow = new QHBoxLayout();
	m_statusLabel = new QLabel(tr("Connecting..."), this);
	bottomRow->addWidget(m_statusLabel, 1);

	m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok, this);
	m_okButton = m_buttonBox->button(QDialogButtonBox::Ok);
	switch (m_mode)
	{
	case Mode::SelectDirectory:
		m_okButton->setText(tr("Select Folder"));
		break;
	case Mode::SelectFiles:
		m_okButton->setText(tr("Select"));
		break;
	case Mode::SelectApplication:
		m_okButton->setText(tr("Select Application"));
		break;
	}
	connect(m_buttonBox, &QDialogButtonBox::accepted, this, [this]() {
		updateSelectionState();
		accept();
	});
	connect(m_buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
	bottomRow->addWidget(m_buttonBox);

	rootLayout->addLayout(bottomRow);
}



void RemoteFileBrowserDialog::connectToComputer(int index)
{
	if (index < 0 || index >= m_interfaces.size())
	{
		return;
	}

	hideErrorBanner();
	m_initialNavigationDone = false;
	m_client->setComputerControlInterface(m_interfaces.at(index));
	m_client->requestStandardPaths();
}



void RemoteFileBrowserDialog::navigateTo(const QString& path)
{
	hideErrorBanner();
	m_filterEdit->clear();
	m_model->setRootPath(path);
}



void RemoteFileBrowserDialog::navigateUp()
{
	const QString parent = RemoteFileSystemClient::parentPath(m_model->rootPath(), m_standardPaths);
	if (parent.isEmpty() == false)
	{
		navigateTo(parent);
	}
}



void RemoteFileBrowserDialog::updateBreadcrumbs(const QString& path)
{
	while (m_breadcrumbLayout->count() > 0)
	{
		auto* item = m_breadcrumbLayout->takeAt(0);
		if (auto* w = item->widget())
		{
			w->deleteLater();
		}
		delete item;
	}

	const auto segments = RemoteFileSystemClient::breadcrumbSegments(path, m_standardPaths);
	for (int i = 0; i < segments.size(); ++i)
	{
		if (i > 0)
		{
			m_breadcrumbLayout->addWidget(new QLabel(QStringLiteral("▸"), m_breadcrumbContainer));
		}
		const auto& seg = segments.at(i);
		auto* btn = new QToolButton(m_breadcrumbContainer);
		btn->setText(seg.first);
		btn->setAutoRaise(true);
		if (i == segments.size() - 1)
		{
			QFont f = btn->font();
			f.setBold(true);
			btn->setFont(f);
		}
		const QString fullPath = seg.second;
		connect(btn, &QToolButton::clicked, this, [this, fullPath]() {
			navigateTo(fullPath);
		});
		m_breadcrumbLayout->addWidget(btn);
	}

	m_breadcrumbLayout->addStretch(1);
}



void RemoteFileBrowserDialog::updateSidebar()
{
	m_sidebar->clear();

	QFileIconProvider icons;
	const auto folderIcon = icons.icon(QFileIconProvider::Folder);
	const auto homeIcon = style()->standardIcon(QStyle::SP_DirHomeIcon);
	const auto appIcon = style()->standardIcon(QStyle::SP_DesktopIcon);
	const auto driveIcon = style()->standardIcon(QStyle::SP_DriveHDIcon);

	auto addPlace = [this](const QString& title, const QString& path, const QIcon& icon) {
		if (path.isEmpty())
		{
			return;
		}
		auto* item = new QListWidgetItem(icon, title, m_sidebar);
		item->setData(Qt::UserRole, path);
		item->setToolTip(path);
	};

	addPlace(tr("Home"), m_standardPaths.home, homeIcon);
	addPlace(tr("Desktop"), m_standardPaths.desktop, folderIcon);
	addPlace(tr("Documents"), m_standardPaths.documents, folderIcon);
	addPlace(tr("Downloads"), m_standardPaths.downloads, folderIcon);
	addPlace(m_standardPaths.isWindows ? tr("Program Files") : tr("Applications"),
			 m_standardPaths.applications, appIcon);
	if (m_standardPaths.applicationsX86.isEmpty() == false)
	{
		addPlace(tr("Program Files (x86)"), m_standardPaths.applicationsX86, appIcon);
	}

	if (m_standardPaths.isWindows)
	{
		addPlace(tr("This PC"), RemoteFileSystem::virtualDrivesPath(), driveIcon);
		for (const auto& drive : m_standardPaths.drives)
		{
			const QString label = drive.endsWith(QLatin1Char('/')) ? drive.left(drive.size() - 1) : drive;
			addPlace(label, drive, driveIcon);
		}
	}
	else
	{
		addPlace(tr("Root (/)"), m_standardPaths.root, driveIcon);
	}
}



void RemoteFileBrowserDialog::updateSelectionState()
{
	m_selectedDirectory.clear();
	m_selectedFilePaths.clear();
	m_selectedFileNames.clear();
	m_selectedAppPath.clear();

	const auto selectedRows = m_treeView->selectionModel()->selectedRows();

	if (m_mode == Mode::SelectDirectory)
	{
		QString chosenDir = m_model->rootPath();
		if (selectedRows.isEmpty() == false)
		{
			const auto entry = m_model->entryForIndex(m_proxyModel->mapToSource(selectedRows.first()));
			if (entry.isNavigableFolder())
			{
				chosenDir = entry.path;
			}
		}
		const bool isVirtualRoot = (chosenDir == RemoteFileSystem::virtualDrivesPath());
		m_selectedDirectory = isVirtualRoot ? QString{} : formatOutputPath(chosenDir);
		m_okButton->setEnabled(chosenDir.isEmpty() == false && isVirtualRoot == false);
		return;
	}

	if (m_mode == Mode::SelectFiles)
	{
		QString chosenDir = m_model->rootPath();
		if (selectedRows.size() == 1)
		{
			const auto entry = m_model->entryForIndex(m_proxyModel->mapToSource(selectedRows.first()));
			if (entry.isNavigableFolder())
			{
				chosenDir = entry.path;
			}
			else
			{
				chosenDir = RemoteFileSystemClient::parentPath(entry.path, m_standardPaths);
				m_selectedFilePaths.append(entry.path);
				m_selectedFileNames.append(entry.name);
			}
		}
		else if (selectedRows.size() > 1)
		{
			for (const auto& proxyIdx : selectedRows)
			{
				const auto entry = m_model->entryForIndex(m_proxyModel->mapToSource(proxyIdx));
				if (entry.isNavigableFolder() == false)
				{
					if (m_selectedFilePaths.isEmpty())
					{
						chosenDir = RemoteFileSystemClient::parentPath(entry.path, m_standardPaths);
					}
					m_selectedFilePaths.append(entry.path);
					m_selectedFileNames.append(entry.name);
				}
			}
		}

		m_selectedDirectory = formatOutputPath(chosenDir);
		m_okButton->setEnabled(chosenDir.isEmpty() == false);
		return;
	}

	if (m_mode == Mode::SelectApplication)
	{
		if (selectedRows.isEmpty() == false)
		{
			const auto entry = m_model->entryForIndex(m_proxyModel->mapToSource(selectedRows.first()));
			if (entry.isAppBundle || entry.isDir == false)
			{
				m_selectedAppPath = entry.path;
			}
		}
		m_okButton->setEnabled(m_selectedAppPath.isEmpty() == false);
	}
}



void RemoteFileBrowserDialog::createNewFolder()
{
	const QString currentDir = m_model->rootPath();
	if (currentDir.isEmpty())
	{
		return;
	}

	bool ok = false;
	const QString name = QInputDialog::getText(this, tr("New folder"),
											   tr("Enter a name for the new folder in \"%1\":").arg(currentDir),
											   QLineEdit::Normal, QString(), &ok)
							 .trimmed();
	if (ok && name.isEmpty() == false)
	{
		m_client->requestCreateDirectory(currentDir, name);
	}
}



void RemoteFileBrowserDialog::showErrorBanner(const QString& message)
{
	m_errorBanner->setText(message);
	m_errorBanner->setVisible(true);
}



void RemoteFileBrowserDialog::hideErrorBanner()
{
	m_errorBanner->clear();
	m_errorBanner->setVisible(false);
}



QString RemoteFileBrowserDialog::formatOutputPath(const QString& rawPath) const
{
	if (m_relativeToHomeCheck && m_relativeToHomeCheck->isChecked())
	{
		return RemoteFileSystemClient::normalizePathRelativeToHome(rawPath, m_standardPaths);
	}
	return rawPath;
}
