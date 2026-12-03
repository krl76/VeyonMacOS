// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>

#include "ComputerControlInterface.h"
#include "RemoteFileSystemClient.h"

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSortFilterProxyModel;
class QToolButton;
class QTreeView;

class RemoteFileSystemModel;

class VEYON_CORE_EXPORT RemoteFileBrowserDialog : public QDialog
{
	Q_OBJECT
public:
	enum class Mode
	{
		SelectDirectory,
		SelectFiles,
		SelectApplication,
	};

	explicit RemoteFileBrowserDialog(const ComputerControlInterfaceList& interfaces,
									 Mode mode,
									 const QString& initialPath = {},
									 QWidget* parent = nullptr);
	~RemoteFileBrowserDialog() override;

	QString selectedDirectory() const;
	QStringList selectedFilePaths() const;
	QStringList selectedFileNames() const;
	QString selectedApplicationPath() const;

private:
	void setupUi();
	void connectToComputer(int index);
	void navigateTo(const QString& path);
	void navigateUp();
	void updateBreadcrumbs(const QString& path);
	void updateSidebar();
	void updateSelectionState();
	void createNewFolder();
	void showErrorBanner(const QString& message);
	void hideErrorBanner();
	QString formatOutputPath(const QString& rawPath) const;

	ComputerControlInterfaceList m_interfaces;
	Mode m_mode;
	QString m_initialPath;
	bool m_initialNavigationDone = false;

	RemoteFileSystemClient* m_client = nullptr;
	RemoteFileSystemModel* m_model = nullptr;
	QSortFilterProxyModel* m_proxyModel = nullptr;
	RemoteFileSystem::StandardPaths m_standardPaths;

	QComboBox* m_computerCombo = nullptr;
	QToolButton* m_upButton = nullptr;
	QToolButton* m_refreshButton = nullptr;
	QToolButton* m_newFolderButton = nullptr;
	QCheckBox* m_showHiddenCheck = nullptr;
	QLineEdit* m_filterEdit = nullptr;
	QWidget* m_breadcrumbContainer = nullptr;
	QHBoxLayout* m_breadcrumbLayout = nullptr;
	QListWidget* m_sidebar = nullptr;
	QTreeView* m_treeView = nullptr;
	QLabel* m_errorBanner = nullptr;
	QLabel* m_statusLabel = nullptr;
	QCheckBox* m_relativeToHomeCheck = nullptr;
	QDialogButtonBox* m_buttonBox = nullptr;
	QPushButton* m_okButton = nullptr;

	QString m_selectedDirectory;
	QStringList m_selectedFilePaths;
	QStringList m_selectedFileNames;
	QString m_selectedAppPath;
};
