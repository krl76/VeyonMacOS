// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>

#include "MacOsScreenCaptureVncServer.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTabWidget;

class MacOsDemoSourceDialog : public QDialog
{
	Q_OBJECT
public:
	explicit MacOsDemoSourceDialog(const MacOsShareableContent& initialContent,
								   bool fullscreenMode,
								   QWidget* parent = nullptr);

	MacOsCaptureTarget selectedTarget() const;

private:
	void populateLists(const MacOsShareableContent& content);
	void refreshContent();
	void updateStartButtonState();
	void loadSettings();
	void saveSettings() const;

	MacOsShareableContent m_content;
	bool m_fullscreenMode{false};
	bool m_isRu{false};

	QTabWidget* m_tabs{nullptr};
	QListWidget* m_displayList{nullptr};
	QListWidget* m_windowList{nullptr};
	QListWidget* m_appList{nullptr};
	QComboBox* m_appDisplayCombo{nullptr};
	QCheckBox* m_excludeMasterCheck{nullptr};
	QComboBox* m_resolutionCombo{nullptr};
	QComboBox* m_aspectCombo{nullptr};
	QLabel* m_hintLabel{nullptr};
	QPushButton* m_refreshButton{nullptr};
	QPushButton* m_startButton{nullptr};
};
