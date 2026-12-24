// SPDX-FileCopyrightText: 2006-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QTimeLine>
#include <QWidget>

#include "ComputerControlInterface.h"

class QActionGroup;
class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QLabel;
class QTimer;

class VncView;
class VncViewWidget;
class RemoteAccessWidget;
class ToolButton;
class H264StreamClient;

// clazy:excludeall=ctor-missing-parent-argument

class RemoteAccessWidgetToolBar : public QWidget
{
	Q_OBJECT
public:
	RemoteAccessWidgetToolBar(RemoteAccessWidget* parent,
							  bool startViewOnly, bool showViewOnlyToggleButton);
	~RemoteAccessWidgetToolBar() override = default;

	void appear();
	void disappear();
	void setPinned(bool pinned);
	bool isPinned() const { return m_pinned; }
	void toggleVisible();
	void updateControls(bool viewOnly);
	void updateScreenSelectActions(int newScreen);


protected:
	void leaveEvent(QEvent* event) override;
	void paintEvent(QPaintEvent* event) override;


private:
	void updatePosition();
	void updateConnectionState();
	void updateScreens();
	void updateFeatureStates();
	void populateDemoMenu();
	void populateActionsMenu();
	void populateNetworkMenu();

	RemoteAccessWidget* m_parent;
	QTimeLine m_showHideTimeLine;

	ToolButton* m_lockButton{nullptr};
	ToolButton* m_demoButton{nullptr};
	ToolButton* m_actionsButton{nullptr};
	ToolButton* m_networkButton{nullptr};
	ToolButton* m_pinButton;
	ToolButton* m_viewOnlyButton;
	ToolButton* m_selectScreenButton;
	ToolButton* m_sendShortcutButton;
	ToolButton* m_screenshotButton;
	ToolButton* m_fullScreenButton;
	ToolButton* m_exitButton;

	QActionGroup* m_screenSelectActions{nullptr};
	bool m_pinned{false};

	static constexpr int ShowHideAnimationDuration = 200;
	static constexpr int DisappearDelay = 500;
};



class RemoteAccessWidget : public QWidget
{
	Q_OBJECT
public:
	explicit RemoteAccessWidget(const ComputerControlInterface::Pointer& computerControlInterface,
								bool startViewOnly, bool showViewOnlyToggleButton);
	~RemoteAccessWidget() override;

	ComputerControlInterface::Pointer computerControlInterface() const
	{
		return m_computerControlInterface;
	}

	VncView* vncView() const;

	void toggleFullScreen(bool);
	void setViewOnly(bool viewOnly);
	void takeScreenshot();
	void updateLayout();
	void startH264Stream(int port, const QByteArray& token);
	void stopH264Stream(bool notifyServer = true);
	bool isH264Active() const;
	H264StreamClient* h264Client() const { return m_h264Client; }

protected:
	bool eventFilter(QObject* object, QEvent* event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	void enterEvent(QEnterEvent* event) override;
#else
	void enterEvent(QEvent* event) override;
#endif
	void leaveEvent(QEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dragMoveEvent(QDragMoveEvent* event) override;
	void dragLeaveEvent(QDragLeaveEvent* event) override;
	void dropEvent(QDropEvent* event) override;

private:
	void updateSize();
	void updateRemoteAccessTitle();
	void showDropToast(const QString& text, bool isError = false);
	void positionDropToast();

	ComputerControlInterface::Pointer m_computerControlInterface;
	VncViewWidget* m_vncView;
	RemoteAccessWidgetToolBar* m_toolBar;
	QLabel* m_dropOverlay{nullptr};
	QLabel* m_dropToast{nullptr};
	QTimer* m_dropToastTimer{nullptr};
	H264StreamClient* m_h264Client{nullptr};
	bool m_h264Requested{false};

	static constexpr int AppearDelay = 500;

	int m_currentScreen{-1};

Q_SIGNALS:
	void screenChangedInRemoteAccessWidget(int newScreen);
};
