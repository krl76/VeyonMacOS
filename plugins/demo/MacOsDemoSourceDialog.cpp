// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "MacOsDemoSourceDialog.h"
#include "PlatformFilesystemFunctions.h"
#include "PlatformPluginInterface.h"
#include "VeyonCore.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {

QString settingsFilePath()
{
	const QString dirPath = VeyonCore::platform().filesystemFunctions().personalAppDataPath();
	QDir().mkpath(dirPath);
	return dirPath + QStringLiteral("/DemoUi.ini");
}

} // namespace

MacOsDemoSourceDialog::MacOsDemoSourceDialog(const MacOsShareableContent& initialContent,
											 bool fullscreenMode,
											 QWidget* parent) :
	QDialog(parent),
	m_content(initialContent),
	m_fullscreenMode(fullscreenMode),
	m_isRu(QLocale::system().language() == QLocale::Russian)
{
	setWindowTitle(m_isRu
		? (fullscreenMode ? QStringLiteral("Демонстрация во весь экран — выбор источника")
						  : QStringLiteral("Демонстрация в окне — выбор источника"))
		: (fullscreenMode ? QStringLiteral("Fullscreen Demo — Choose Source")
						  : QStringLiteral("Window Demo — Choose Source")));
	setMinimumSize(640, 500);
	resize(680, 540);

	auto* rootLayout = new QVBoxLayout(this);
	rootLayout->setContentsMargins(18, 16, 18, 16);
	rootLayout->setSpacing(12);

	auto* headerLabel = new QLabel(
		m_isRu
			? (fullscreenMode
				   ? QStringLiteral("<b>Выберите, что показать ученикам (во весь экран с блокировкой ввода)</b>")
				   : QStringLiteral("<b>Выберите, что показать ученикам (в отдельном окне)</b>"))
			: (fullscreenMode
				   ? QStringLiteral("<b>Choose what to share with students (fullscreen, input locked)</b>")
				   : QStringLiteral("<b>Choose what to share with students (in a window)</b>")),
		this);
	headerLabel->setWordWrap(true);
	rootLayout->addWidget(headerLabel);

	m_tabs = new QTabWidget(this);

	// --- Tab 1: Entire Display ---
	auto* displayPage = new QWidget(this);
	auto* displayLayout = new QVBoxLayout(displayPage);
	displayLayout->setContentsMargins(10, 10, 10, 10);
	displayLayout->setSpacing(10);

	m_displayList = new QListWidget(displayPage);
	m_displayList->setIconSize(QSize(28, 28));
	m_displayList->setSpacing(2);
	displayLayout->addWidget(m_displayList, 1);

	m_excludeMasterCheck = new QCheckBox(
		m_isRu ? QStringLiteral("Скрывать окно Veyon Master из трансляции (рекомендуется)")
			   : QStringLiteral("Hide Veyon Master window from broadcast (recommended)"),
		displayPage);
	m_excludeMasterCheck->setChecked(true);
	displayLayout->addWidget(m_excludeMasterCheck);

	m_tabs->addTab(displayPage, m_isRu ? QStringLiteral("Весь экран") : QStringLiteral("Display"));

	// --- Tab 2: Single Window ---
	auto* windowPage = new QWidget(this);
	auto* windowLayout = new QVBoxLayout(windowPage);
	windowLayout->setContentsMargins(10, 10, 10, 10);
	windowLayout->setSpacing(8);

	auto* windowTip = new QLabel(
		m_isRu ? QStringLiteral(
					 "Ученики увидят только выбранное окно (уведомления и другие окна скрыты).<br>"
					 "<b>Режим докладчика (Keynote / PowerPoint / Google Slides):</b> запустите слайды в окне и откройте "
					 "«Экран докладчика» в отдельном окне — выберите здесь окно со слайдами, а заметки докладчика держите на MacBook!")
			   : QStringLiteral(
					 "Students see only the selected window (notifications and other apps stay private).<br>"
					 "<b>Presenter View (Keynote / PowerPoint / Google Slides):</b> play slides in a window with Presenter Display "
					 "in a second window — select the slides window here so students only see full-screen slides!"),
		windowPage);
	windowTip->setTextFormat(Qt::RichText);
	windowTip->setWordWrap(true);
	windowLayout->addWidget(windowTip);

	m_windowList = new QListWidget(windowPage);
	m_windowList->setIconSize(QSize(28, 28));
	m_windowList->setSpacing(2);
	windowLayout->addWidget(m_windowList, 1);

	m_tabs->addTab(windowPage, m_isRu ? QStringLiteral("Окно") : QStringLiteral("Window"));

	// --- Tab 3: Application ---
	auto* appPage = new QWidget(this);
	auto* appLayout = new QVBoxLayout(appPage);
	appLayout->setContentsMargins(10, 10, 10, 10);
	appLayout->setSpacing(8);

	auto* appTip = new QLabel(
		m_isRu ? QStringLiteral("Показывает все окна выбранного приложения на экране (удобно для Keynote / PowerPoint при запуске показа слайдов).")
			   : QStringLiteral("Shares all windows of the chosen app on the display (ideal for Keynote / PowerPoint slideshows)."),
		appPage);
	appTip->setWordWrap(true);
	appLayout->addWidget(appTip);

	m_appList = new QListWidget(appPage);
	m_appList->setIconSize(QSize(28, 28));
	m_appList->setSpacing(2);
	appLayout->addWidget(m_appList, 1);

	auto* appDisplayRow = new QHBoxLayout();
	appDisplayRow->addWidget(new QLabel(m_isRu ? QStringLiteral("Экран приложения:") : QStringLiteral("Display:"), appPage));
	m_appDisplayCombo = new QComboBox(appPage);
	appDisplayRow->addWidget(m_appDisplayCombo, 1);
	appLayout->addLayout(appDisplayRow);

	m_tabs->addTab(appPage, m_isRu ? QStringLiteral("Приложение") : QStringLiteral("Application"));

	rootLayout->addWidget(m_tabs, 1);

	// --- Resolution / Quality row ---
	auto* qualityRow = new QHBoxLayout();
	qualityRow->setSpacing(10);
	qualityRow->addWidget(new QLabel(m_isRu ? QStringLiteral("Разрешение трансляции:") : QStringLiteral("Broadcast resolution:"), this));

	m_resolutionCombo = new QComboBox(this);
	m_resolutionCombo->addItem(
		m_isRu ? QStringLiteral("Full HD (до 1920×1080) — оптимально для Wi-Fi")
			   : QStringLiteral("Full HD (up to 1920×1080) — best for Wi-Fi"),
		static_cast<int>(MacOsCaptureTarget::ResolutionPreset::Cap1080p));
	m_resolutionCombo->addItem(
		m_isRu ? QStringLiteral("2K / QHD (до 2560×1440) — для больших мониторов")
			   : QStringLiteral("2K / QHD (up to 2560×1440) — for large displays"),
		static_cast<int>(MacOsCaptureTarget::ResolutionPreset::Cap1440p));
	m_resolutionCombo->addItem(
		m_isRu ? QStringLiteral("Оригинал Retina (максимальная чёткость)")
			   : QStringLiteral("Native Retina (maximum sharpness)"),
		static_cast<int>(MacOsCaptureTarget::ResolutionPreset::NativeLogical));
	m_resolutionCombo->addItem(
		m_isRu ? QStringLiteral("Экономный (до 1280×720) — для 20+ ПК / слабого Wi-Fi")
			   : QStringLiteral("Compact (up to 1280×720) — for 20+ PCs / slow Wi-Fi"),
		static_cast<int>(MacOsCaptureTarget::ResolutionPreset::Cap720p));
	qualityRow->addWidget(m_resolutionCombo, 1);
	rootLayout->addLayout(qualityRow);

	// --- Aspect Ratio / Adaptation row ---
	auto* aspectRow = new QHBoxLayout();
	aspectRow->setSpacing(10);
	aspectRow->addWidget(new QLabel(m_isRu ? QStringLiteral("Формат экрана учеников:") : QStringLiteral("Student screen fit:"), this));

	m_aspectCombo = new QComboBox(this);
	m_aspectCombo->addItem(
		m_isRu ? QStringLiteral("16:9 — на весь экран без чёрных полос (рекомендуется)")
			   : QStringLiteral("16:9 — fill entire screen without black bars (recommended)"),
		static_cast<int>(MacOsCaptureTarget::AspectMode::Fit16x9Stretch));
	m_aspectCombo->addItem(
		m_isRu ? QStringLiteral("16:9 — по центру (сохранить пропорции)")
			   : QStringLiteral("16:9 — centered (keep aspect ratio)"),
		static_cast<int>(MacOsCaptureTarget::AspectMode::Fit16x9Centered));
	m_aspectCombo->addItem(
		m_isRu ? QStringLiteral("Исходные пропорции (как на Mac)")
			   : QStringLiteral("Original aspect ratio (as on Mac)"),
		static_cast<int>(MacOsCaptureTarget::AspectMode::Original));
	aspectRow->addWidget(m_aspectCombo, 1);
	rootLayout->addLayout(aspectRow);

	m_hintLabel = new QLabel(
		m_isRu ? QStringLiteral("Совет: если включён брандмауэр macOS, при первом показе разрешите входящие подключения для Veyon Master.")
			   : QStringLiteral("Tip: if macOS Firewall is enabled, click Allow when prompted for incoming connections to Veyon Master."),
		this);
	m_hintLabel->setWordWrap(true);
	m_hintLabel->setStyleSheet(QStringLiteral("color: gray; font-size: 12px;"));
	rootLayout->addWidget(m_hintLabel);

	// --- Action Buttons ---
	auto* buttonRow = new QHBoxLayout();
	m_refreshButton = new QPushButton(m_isRu ? QStringLiteral("Обновить список") : QStringLiteral("Refresh"), this);
	buttonRow->addWidget(m_refreshButton);
	buttonRow->addStretch(1);

	auto* cancelButton = new QPushButton(m_isRu ? QStringLiteral("Отмена") : QStringLiteral("Cancel"), this);
	m_startButton = new QPushButton(m_isRu ? QStringLiteral("Начать демонстрацию") : QStringLiteral("Start Demo"), this);
	m_startButton->setDefault(true);
	buttonRow->addWidget(cancelButton);
	buttonRow->addWidget(m_startButton);
	rootLayout->addLayout(buttonRow);

	connect(m_refreshButton, &QPushButton::clicked, this, &MacOsDemoSourceDialog::refreshContent);
	connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
	connect(m_startButton, &QPushButton::clicked, this, [this]() {
		saveSettings();
		accept();
	});

	connect(m_tabs, &QTabWidget::currentChanged, this, &MacOsDemoSourceDialog::updateStartButtonState);
	connect(m_displayList, &QListWidget::currentRowChanged, this, &MacOsDemoSourceDialog::updateStartButtonState);
	connect(m_windowList, &QListWidget::currentRowChanged, this, &MacOsDemoSourceDialog::updateStartButtonState);
	connect(m_appList, &QListWidget::currentRowChanged, this, &MacOsDemoSourceDialog::updateStartButtonState);

	auto acceptOnDoubleClick = [this](QListWidgetItem* item) {
		if (item && m_startButton->isEnabled())
		{
			saveSettings();
			accept();
		}
	};
	connect(m_displayList, &QListWidget::itemDoubleClicked, this, acceptOnDoubleClick);
	connect(m_windowList, &QListWidget::itemDoubleClicked, this, acceptOnDoubleClick);
	connect(m_appList, &QListWidget::itemDoubleClicked, this, acceptOnDoubleClick);

	loadSettings();
	populateLists(m_content);
	updateStartButtonState();
}

MacOsCaptureTarget MacOsDemoSourceDialog::selectedTarget() const
{
	MacOsCaptureTarget target;
	target.excludeVeyonMaster = m_excludeMasterCheck->isChecked();
	target.resolutionPreset = static_cast<MacOsCaptureTarget::ResolutionPreset>(
		m_resolutionCombo->currentData().toInt());
	target.aspectMode = static_cast<MacOsCaptureTarget::AspectMode>(
		m_aspectCombo->currentData().toInt());

	const int tab = m_tabs->currentIndex();
	if (tab == 1)
	{
		target.mode = MacOsCaptureTarget::Mode::Window;
		if (auto* item = m_windowList->currentItem())
		{
			target.windowId = item->data(Qt::UserRole).toUInt();
		}
	}
	else if (tab == 2)
	{
		target.mode = MacOsCaptureTarget::Mode::Application;
		if (auto* item = m_appList->currentItem())
		{
			target.appPid = item->data(Qt::UserRole).toInt();
		}
		target.displayId = m_appDisplayCombo->currentData().toUInt();
	}
	else
	{
		target.mode = MacOsCaptureTarget::Mode::Display;
		if (auto* item = m_displayList->currentItem())
		{
			target.displayId = item->data(Qt::UserRole).toUInt();
		}
	}

	return target;
}

void MacOsDemoSourceDialog::populateLists(const MacOsShareableContent& content)
{
	m_content = content;

	m_displayList->clear();
	m_appDisplayCombo->clear();
	int primaryRow = 0;
	for (int i = 0; i < content.displays.size(); ++i)
	{
		const auto& d = content.displays[i];
		const QString suffix = d.isPrimary
			? (m_isRu ? QStringLiteral(" • Основной") : QStringLiteral(" • Primary"))
			: QString();
		const QString label = QStringLiteral("%1  (%2×%3%4)").arg(d.name).arg(d.width).arg(d.height).arg(suffix);

		auto* item = new QListWidgetItem(label, m_displayList);
		item->setData(Qt::UserRole, static_cast<uint>(d.displayId));
		item->setSizeHint(QSize(0, 40));

		m_appDisplayCombo->addItem(label, static_cast<uint>(d.displayId));
		if (d.isPrimary)
		{
			primaryRow = i;
		}
	}
	if (m_displayList->count() > 0)
	{
		m_displayList->setCurrentRow(primaryRow);
		m_appDisplayCombo->setCurrentIndex(primaryRow);
	}

	m_windowList->clear();
	for (const auto& w : content.windows)
	{
		const QString label = (w.title == w.appName)
			? QStringLiteral("%1  (%2×%3)").arg(w.appName).arg(w.width).arg(w.height)
			: QStringLiteral("%1 — %2  (%3×%4)").arg(w.appName, w.title).arg(w.width).arg(w.height);
		auto* item = new QListWidgetItem(w.appIcon, label, m_windowList);
		item->setData(Qt::UserRole, static_cast<uint>(w.windowId));
		item->setSizeHint(QSize(0, 40));
	}
	if (m_windowList->count() > 0)
	{
		m_windowList->setCurrentRow(0);
	}

	m_appList->clear();
	for (const auto& a : content.applications)
	{
		const QString winText = m_isRu
			? QStringLiteral("%1 (окон: %2)").arg(a.name).arg(a.windowCount)
			: QStringLiteral("%1 (%2 window%3)").arg(a.name).arg(a.windowCount).arg(a.windowCount == 1 ? QString() : QStringLiteral("s"));
		auto* item = new QListWidgetItem(a.appIcon, winText, m_appList);
		item->setData(Qt::UserRole, a.pid);
		item->setSizeHint(QSize(0, 40));
	}
	if (m_appList->count() > 0)
	{
		m_appList->setCurrentRow(0);
	}
}

void MacOsDemoSourceDialog::refreshContent()
{
	MacOsShareableContent fresh;
	QString error;
	if (!MacOsScreenCaptureVncServer::enumerateShareableContent(fresh, error))
	{
		QMessageBox::warning(this, windowTitle(), error);
		return;
	}
	populateLists(fresh);
	updateStartButtonState();
}

void MacOsDemoSourceDialog::updateStartButtonState()
{
	bool enabled = false;
	switch (m_tabs->currentIndex())
	{
	case 0:
		enabled = (m_displayList->currentItem() != nullptr);
		break;
	case 1:
		enabled = (m_windowList->currentItem() != nullptr);
		break;
	case 2:
		enabled = (m_appList->currentItem() != nullptr && m_appDisplayCombo->count() > 0);
		break;
	default:
		break;
	}
	m_startButton->setEnabled(enabled);
}

void MacOsDemoSourceDialog::loadSettings()
{
	QSettings settings(settingsFilePath(), QSettings::IniFormat);
	m_excludeMasterCheck->setChecked(settings.value(QStringLiteral("Demo/ExcludeVeyonMaster"), true).toBool());

	const int preset = settings.value(QStringLiteral("Demo/ResolutionPreset"),
									  static_cast<int>(MacOsCaptureTarget::ResolutionPreset::Cap1080p)).toInt();
	const int idx = m_resolutionCombo->findData(preset);
	if (idx >= 0)
	{
		m_resolutionCombo->setCurrentIndex(idx);
	}

	const int aspect = settings.value(QStringLiteral("Demo/AspectMode"),
									  static_cast<int>(MacOsCaptureTarget::AspectMode::Fit16x9Stretch)).toInt();
	const int aspectIdx = m_aspectCombo->findData(aspect);
	if (aspectIdx >= 0)
	{
		m_aspectCombo->setCurrentIndex(aspectIdx);
	}
}

void MacOsDemoSourceDialog::saveSettings() const
{
	QSettings settings(settingsFilePath(), QSettings::IniFormat);
	settings.setValue(QStringLiteral("Demo/ExcludeVeyonMaster"), m_excludeMasterCheck->isChecked());
	settings.setValue(QStringLiteral("Demo/ResolutionPreset"), m_resolutionCombo->currentData().toInt());
	settings.setValue(QStringLiteral("Demo/AspectMode"), m_aspectCombo->currentData().toInt());
}
