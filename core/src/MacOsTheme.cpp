// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QStyleFactory>
#include <QToolTip>

#include "MacOsTheme.h"

namespace MacOsTheme {

void apply(QApplication* app, bool dark)
{
	if (app == nullptr)
	{
		return;
	}

	app->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

	// Modern macOS Sequoia-inspired color tokens
	const QString bgWindow       = dark ? QStringLiteral("#1A1D23") : QStringLiteral("#F3F5F9");
	const QString bgSurface      = dark ? QStringLiteral("#22262E") : QStringLiteral("#FFFFFF");
	const QString bgElevated     = dark ? QStringLiteral("#2A2F3A") : QStringLiteral("#FFFFFF");
	const QString bgInput        = dark ? QStringLiteral("#1F232B") : QStringLiteral("#FFFFFF");
	const QString bgHover        = dark ? QStringLiteral("#313744") : QStringLiteral("#EBF0F6");
	const QString bgPressed      = dark ? QStringLiteral("#3A4150") : QStringLiteral("#DFE7F0");
	const QString bgHeader       = dark ? QStringLiteral("#262B34") : QStringLiteral("#F7F9FC");
	const QString bgAltRow       = dark ? QStringLiteral("#20242C") : QStringLiteral("#F8FAFC");
	const QString border         = dark ? QStringLiteral("#343A47") : QStringLiteral("#D7DFEA");
	const QString borderSubtle   = dark ? QStringLiteral("#2C313C") : QStringLiteral("#E4EAF2");
	const QString textPrimary    = dark ? QStringLiteral("#EDF1F7") : QStringLiteral("#161B22");
	const QString textSecondary  = dark ? QStringLiteral("#97A3B4") : QStringLiteral("#5B6678");
	const QString textDisabled   = dark ? QStringLiteral("#5C6575") : QStringLiteral("#9AA4B2");
	const QString accent         = dark ? QStringLiteral("#0EA5E9") : QStringLiteral("#0284C7");
	const QString accentHover    = dark ? QStringLiteral("#38BDF8") : QStringLiteral("#0369A1");
	const QString accentSubtle   = dark ? QStringLiteral("rgba(14, 165, 233, 0.22)") : QStringLiteral("rgba(2, 132, 199, 0.14)");
	const QString accentBorder   = dark ? QStringLiteral("#38BDF8") : QStringLiteral("#0284C7");
	const QString scrollThumb    = dark ? QStringLiteral("rgba(255, 255, 255, 0.22)") : QStringLiteral("rgba(0, 0, 0, 0.20)");
	const QString scrollThumbHov = dark ? QStringLiteral("rgba(255, 255, 255, 0.36)") : QStringLiteral("rgba(0, 0, 0, 0.35)");
	const QString tooltipBg      = dark ? QStringLiteral("#2D333F") : QStringLiteral("#1E242E");
	const QString tooltipBorder  = dark ? QStringLiteral("#424A5A") : QStringLiteral("#2F3746");

	QPalette palette;
	palette.setColor(QPalette::Window, QColor(bgWindow));
	palette.setColor(QPalette::WindowText, QColor(textPrimary));
	palette.setColor(QPalette::Base, QColor(bgSurface));
	palette.setColor(QPalette::AlternateBase, QColor(bgAltRow));
	palette.setColor(QPalette::ToolTipBase, QColor(tooltipBg));
	palette.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#F8FAFC")));
	palette.setColor(QPalette::Text, QColor(textPrimary));
	palette.setColor(QPalette::PlaceholderText, QColor(textSecondary));
	palette.setColor(QPalette::Button, QColor(bgElevated));
	palette.setColor(QPalette::ButtonText, QColor(textPrimary));
	palette.setColor(QPalette::BrightText, Qt::white);
	palette.setColor(QPalette::Highlight, QColor(accent));
	palette.setColor(QPalette::HighlightedText, Qt::white);
	palette.setColor(QPalette::Link, QColor(accent));
	palette.setColor(QPalette::LinkVisited, QColor(accentHover));
	palette.setColor(QPalette::Mid, QColor(border));
	palette.setColor(QPalette::Dark, QColor(borderSubtle));
	palette.setColor(QPalette::Light, QColor(bgHover));
	palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(textDisabled));
	palette.setColor(QPalette::Disabled, QPalette::Text, QColor(textDisabled));
	palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(textDisabled));
	app->setPalette(palette);
	QToolTip::setPalette(palette);

	QString qss = QStringLiteral(R"(
		* {
			outline: none;
		}

		QMainWindow, QDialog {
			background-color: %BG_WINDOW%;
			color: %TEXT_PRIMARY%;
		}

		QWidget {
			color: %TEXT_PRIMARY%;
		}

		/* Top Toolbar */
		QToolBar {
			background-color: %BG_SURFACE%;
			border: none;
			border-bottom: 1px solid %BORDER%;
			spacing: 4px;
			padding: 6px 8px;
		}

		QToolBar::separator {
			background-color: %BORDER%;
			width: 1px;
			margin: 6px 4px;
		}

		QToolButton {
			background-color: transparent;
			border: 1px solid transparent;
			border-radius: 9px;
			padding: 5px 8px;
			color: %TEXT_PRIMARY%;
		}

		QToolButton:hover {
			background-color: %BG_HOVER%;
			border-color: %BORDER_SUBTLE%;
		}

		QToolButton:pressed {
			background-color: %BG_PRESSED%;
		}

		QToolButton:checked {
			background-color: %ACCENT_SUBTLE%;
			border: 1px solid %ACCENT_BORDER%;
			color: %TEXT_PRIMARY%;
		}

		QToolButton:disabled {
			color: %TEXT_DISABLED%;
		}

		QToolButton::menu-indicator {
			image: none;
			width: 0px;
		}

		/* Status Bar */
		QStatusBar {
			background-color: %BG_SURFACE%;
			border-top: 1px solid %BORDER%;
			padding: 4px 8px;
		}

		QStatusBar::item {
			border: none;
		}

		/* Configurator Left Sidebar */
		QListWidget#pageSelector {
			background-color: %BG_SURFACE%;
			border: none;
			border-right: 1px solid %BORDER%;
			padding: 8px 6px;
			outline: none;
		}

		QListWidget#pageSelector::item {
			border-radius: 8px;
			padding: 6px 10px;
			margin: 2px 2px;
			color: %TEXT_PRIMARY%;
		}

		QListWidget#pageSelector::item:hover {
			background-color: %BG_HOVER%;
		}

		QListWidget#pageSelector::item:selected {
			background-color: %ACCENT%;
			color: #FFFFFF;
			font-weight: 600;
		}

		/* Cards / GroupBoxes */
		QGroupBox {
			background-color: %BG_SURFACE%;
			border: 1px solid %BORDER%;
			border-radius: 10px;
			margin-top: 24px;
			padding: 14px 14px 12px 14px;
			font-weight: normal;
		}

		QGroupBox::title {
			subcontrol-origin: margin;
			subcontrol-position: top left;
			top: 2px;
			left: 6px;
			padding: 0 4px;
			color: %TEXT_SECONDARY%;
			font-weight: 600;
			background-color: transparent;
		}

		/* Scroll Area */
		QScrollArea {
			border: none;
			background-color: transparent;
		}

		QScrollArea > QWidget > QWidget {
			background-color: transparent;
		}

		/* Buttons */
		QPushButton {
			background-color: %BG_ELEVATED%;
			border: 1px solid %BORDER%;
			border-radius: 7px;
			padding: 6px 14px;
			min-height: 18px;
			color: %TEXT_PRIMARY%;
			font-weight: 500;
		}

		QPushButton:hover {
			background-color: %BG_HOVER%;
			border-color: %ACCENT_BORDER%;
		}

		QPushButton:pressed {
			background-color: %BG_PRESSED%;
		}

		QPushButton:default {
			background-color: %ACCENT%;
			border-color: %ACCENT%;
			color: #FFFFFF;
			font-weight: 600;
		}

		QPushButton:default:hover {
			background-color: %ACCENT_HOVER%;
			border-color: %ACCENT_HOVER%;
		}

		QPushButton:disabled {
			background-color: %BG_WINDOW%;
			border-color: %BORDER_SUBTLE%;
			color: %TEXT_DISABLED%;
		}

		/* Inputs */
		QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QTextEdit, QPlainTextEdit {
			background-color: %BG_INPUT%;
			border: 1px solid %BORDER%;
			border-radius: 7px;
			padding: 5px 9px;
			color: %TEXT_PRIMARY%;
			selection-background-color: %ACCENT%;
			selection-color: #FFFFFF;
		}

		QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus, QTextEdit:focus, QPlainTextEdit:focus {
			border: 1.5px solid %ACCENT%;
		}

		QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled {
			color: %TEXT_DISABLED%;
			background-color: %BG_WINDOW%;
		}

		QComboBox::drop-down {
			subcontrol-origin: padding;
			subcontrol-position: top right;
			width: 26px;
			border: none;
			border-left: 1px solid %BORDER_SUBTLE%;
		}

		QComboBox::down-arrow {
			image: url(%CHEVRON_DOWN%);
			width: 12px;
			height: 12px;
		}

		QComboBox QAbstractItemView {
			background-color: %BG_SURFACE%;
			border: 1px solid %BORDER%;
			border-radius: 8px;
			padding: 4px;
			selection-background-color: %ACCENT%;
			selection-color: #FFFFFF;
		}

		/* Tables, Trees & Lists */
		QTableView, QTableWidget, QTreeView, QTreeWidget, QListView, QListWidget {
			background-color: %BG_SURFACE%;
			alternate-background-color: %BG_ALT_ROW%;
			border: 1px solid %BORDER%;
			border-radius: 8px;
			gridline-color: %BORDER_SUBTLE%;
			selection-background-color: %ACCENT_SUBTLE%;
			selection-color: %TEXT_PRIMARY%;
		}

		QTableView::item, QTreeView::item, QListView::item {
			padding: 4px 6px;
		}

		QTableView::item:selected, QTreeView::item:selected {
			background-color: %ACCENT_SUBTLE%;
			color: %TEXT_PRIMARY%;
		}

		QHeaderView::section {
			background-color: %BG_HEADER%;
			color: %TEXT_SECONDARY%;
			border: none;
			border-right: 1px solid %BORDER_SUBTLE%;
			border-bottom: 1px solid %BORDER%;
			padding: 6px 10px;
			font-weight: 600;
		}

		QHeaderView::section:last {
			border-right: none;
		}

		/* Tabs */
		QTabWidget::pane {
			background-color: %BG_SURFACE%;
			border: 1px solid %BORDER%;
			border-radius: 8px;
			top: -1px;
		}

		QTabBar::tab {
			background-color: transparent;
			border: 1px solid transparent;
			border-top-left-radius: 7px;
			border-top-right-radius: 7px;
			padding: 7px 14px;
			margin-right: 2px;
			color: %TEXT_SECONDARY%;
			font-weight: 500;
		}

		QTabBar::tab:hover {
			background-color: %BG_HOVER%;
			color: %TEXT_PRIMARY%;
		}

		QTabBar::tab:selected {
			background-color: %BG_SURFACE%;
			border-color: %BORDER%;
			border-bottom-color: %BG_SURFACE%;
			color: %TEXT_PRIMARY%;
			font-weight: 600;
		}

		/* Sliders */
		QSlider::groove:horizontal {
			height: 4px;
			background-color: %BORDER%;
			border-radius: 2px;
		}

		QSlider::sub-page:horizontal {
			background-color: %ACCENT%;
			border-radius: 2px;
		}

		QSlider::handle:horizontal {
			background-color: #FFFFFF;
			border: 2px solid %ACCENT%;
			width: 14px;
			height: 14px;
			margin: -6px 0;
			border-radius: 8px;
		}

		QSlider::handle:horizontal:hover {
			background-color: %ACCENT_HOVER%;
			border-color: %ACCENT_HOVER%;
		}

		/* Progress Bar */
		QProgressBar {
			background-color: %BG_INPUT%;
			border: 1px solid %BORDER%;
			border-radius: 6px;
			text-align: center;
			min-height: 16px;
			color: %TEXT_PRIMARY%;
		}

		QProgressBar::chunk {
			background-color: %ACCENT%;
			border-radius: 5px;
		}

		/* CheckBox & RadioButton */
		QCheckBox, QRadioButton {
			spacing: 8px;
			font-weight: normal;
		}

		QCheckBox::indicator {
			width: 16px;
			height: 16px;
			border-radius: 4px;
			border: 1.5px solid %BORDER%;
			background-color: %BG_INPUT%;
		}

		QCheckBox::indicator:hover {
			border-color: %ACCENT%;
		}

		QCheckBox::indicator:checked {
			background-color: %ACCENT%;
			border-color: %ACCENT%;
			image: url(:/core/macos-checkmark.png);
		}

		QCheckBox::indicator:checked:hover {
			background-color: %ACCENT_HOVER%;
			border-color: %ACCENT_HOVER%;
			image: url(:/core/macos-checkmark.png);
		}

		QRadioButton::indicator {
			width: 16px;
			height: 16px;
			border-radius: 9px;
			border: 1.5px solid %BORDER%;
			background-color: %BG_INPUT%;
		}

		QRadioButton::indicator:hover {
			border-color: %ACCENT%;
		}

		QRadioButton::indicator:checked {
			border: 1.5px solid %ACCENT%;
			background: qradialgradient(
				cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5,
				stop:0 #FFFFFF, stop:0.38 #FFFFFF,
				stop:0.44 %ACCENT%, stop:1 %ACCENT%
			);
		}

		/* Menus & Tooltips */
		QMenu {
			background-color: %BG_SURFACE%;
			border: 1px solid %BORDER%;
			border-radius: 10px;
			padding: 5px;
		}

		QMenu::item {
			padding: 6px 22px 6px 12px;
			border-radius: 6px;
			color: %TEXT_PRIMARY%;
		}

		QMenu::item:selected {
			background-color: %ACCENT%;
			color: #FFFFFF;
		}

		QMenu::separator {
			height: 1px;
			background-color: %BORDER_SUBTLE%;
			margin: 4px 8px;
		}

		QToolTip {
			background-color: %TOOLTIP_BG%;
			color: #F8FAFC;
			border: 1px solid %TOOLTIP_BORDER%;
			border-radius: 7px;
			padding: 6px 10px;
		}

		/* Modern Thin Scrollbars */
		QScrollBar:vertical {
			background: transparent;
			width: 10px;
			margin: 2px;
		}

		QScrollBar::handle:vertical {
			background-color: %SCROLL_THUMB%;
			border-radius: 4px;
			min-height: 28px;
		}

		QScrollBar::handle:vertical:hover {
			background-color: %SCROLL_THUMB_HOVER%;
		}

		QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
		QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
			background: transparent;
			height: 0px;
		}

		QScrollBar:horizontal {
			background: transparent;
			height: 10px;
			margin: 2px;
		}

		QScrollBar::handle:horizontal {
			background-color: %SCROLL_THUMB%;
			border-radius: 4px;
			min-width: 28px;
		}

		QScrollBar::handle:horizontal:hover {
			background-color: %SCROLL_THUMB_HOVER%;
		}

		QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
		QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
			background: transparent;
			width: 0px;
		}

		/* Splitters */
		QSplitter::handle {
			background-color: %BORDER_SUBTLE%;
		}

		QSplitter::handle:hover {
			background-color: %ACCENT%;
		}
	)");

	qss.replace(QStringLiteral("%BG_WINDOW%"), bgWindow);
	qss.replace(QStringLiteral("%BG_SURFACE%"), bgSurface);
	qss.replace(QStringLiteral("%BG_ELEVATED%"), bgElevated);
	qss.replace(QStringLiteral("%BG_INPUT%"), bgInput);
	qss.replace(QStringLiteral("%BG_HOVER%"), bgHover);
	qss.replace(QStringLiteral("%BG_PRESSED%"), bgPressed);
	qss.replace(QStringLiteral("%BG_HEADER%"), bgHeader);
	qss.replace(QStringLiteral("%BG_ALT_ROW%"), bgAltRow);
	qss.replace(QStringLiteral("%BORDER%"), border);
	qss.replace(QStringLiteral("%BORDER_SUBTLE%"), borderSubtle);
	qss.replace(QStringLiteral("%TEXT_PRIMARY%"), textPrimary);
	qss.replace(QStringLiteral("%TEXT_SECONDARY%"), textSecondary);
	qss.replace(QStringLiteral("%TEXT_DISABLED%"), textDisabled);
	qss.replace(QStringLiteral("%ACCENT%"), accent);
	qss.replace(QStringLiteral("%ACCENT_HOVER%"), accentHover);
	qss.replace(QStringLiteral("%ACCENT_SUBTLE%"), accentSubtle);
	qss.replace(QStringLiteral("%ACCENT_BORDER%"), accentBorder);
	qss.replace(QStringLiteral("%SCROLL_THUMB%"), scrollThumb);
	qss.replace(QStringLiteral("%SCROLL_THUMB_HOVER%"), scrollThumbHov);
	qss.replace(QStringLiteral("%TOOLTIP_BG%"), tooltipBg);
	qss.replace(QStringLiteral("%TOOLTIP_BORDER%"), tooltipBorder);
	qss.replace(QStringLiteral("%CHEVRON_DOWN%"),
				dark ? QStringLiteral(":/core/macos-chevron-down-dark.png")
					 : QStringLiteral(":/core/macos-chevron-down-light.png"));

	app->setStyleSheet(qss);
}

}
