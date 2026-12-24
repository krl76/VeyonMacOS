// SPDX-FileCopyrightText: 2006-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QIcon>

#include "DemoClient.h"
#include "H264Codec.h"
#include "H264StreamTransport.h"
#include "LockWidget.h"
#include "PlatformCoreFunctions.h"
#include "VeyonConfiguration.h"
#include "VncConnection.h"
#include "VncViewWidget.h"


DemoClient::DemoClient(const QString& host, int port, bool fullscreen, QRect viewport, QObject* parent,
					   int h264Port, const QByteArray& h264Token) :
	QObject(parent),
	m_computerControlInterface(ComputerControlInterface::Pointer::create(Computer({}, host, host), port, this))
{
	if (fullscreen)
	{
		m_toplevel = new LockWidget(LockWidget::NoBackground);
	}
	else
	{
		m_toplevel = new QWidget();
		m_toplevel->setWindowFlags(Qt::Window | Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowMinMaxButtonsHint);
		m_toplevel->move(0, 0);
	}

	m_toplevel->setWindowTitle(tr("Veyon Demo"));
	m_toplevel->setWindowIcon(QPixmap(QStringLiteral(":/core/icon64.png")));
	m_toplevel->setAttribute(Qt::WA_DeleteOnClose, false);
	m_toplevel->installEventFilter(this);

	m_vncView = new VncViewWidget(m_computerControlInterface, viewport, m_toplevel);

	connect(m_toplevel, &QObject::destroyed, this, &DemoClient::viewDestroyed);
	connect(m_vncView, &VncViewWidget::sizeHintChanged, this, &DemoClient::resizeToplevelWidget);

	if (fullscreen == false)
	{
		m_toplevel->show();
	}

	resizeToplevelWidget();

	VeyonCore::platform().coreFunctions().raiseWindow(m_toplevel, fullscreen);

	VeyonCore::platform().coreFunctions().disableScreenSaver();

	// Upgrade to H.264 stream when advertised by server; fall back seamlessly to VNC on error/disconnect
	if (h264Port > 0 && !h264Token.isEmpty() && VeyonCore::config().h264StreamingEnabled() && H264Decoder::isAvailable())
	{
		m_h264Client = new H264StreamClient(this);
		connect(m_h264Client, &H264StreamClient::frameDecoded, this, [this](const QImage& frame) {
			if (m_vncView)
			{
				if (m_vncView->hasExternalFrame() == false && m_vncView->connection())
				{
					m_vncView->connection()->setSkipFramebufferUpdates(true);
				}
				m_vncView->setExternalFrame(frame);
			}
		});
		auto fallbackToVnc = [this]() {
			if (m_vncView)
			{
				m_vncView->clearExternalFrame();
				if (m_vncView->connection())
				{
					m_vncView->connection()->setSkipFramebufferUpdates(false);
				}
			}
		};
		connect(m_h264Client, &H264StreamClient::disconnected, this, fallbackToVnc);
		connect(m_h264Client, &H264StreamClient::errorOccurred, this, [fallbackToVnc](const QString& reason) {
			vDebug() << "DemoClient H.264 fallback to VNC:" << reason;
			fallbackToVnc();
		});
		m_h264Client->connectToHost(host, h264Port, h264Token);
	}
}



DemoClient::~DemoClient()
{
	if (m_h264Client)
	{
		m_h264Client->disconnectFromHost();
		delete m_h264Client;
		m_h264Client = nullptr;
	}
	VeyonCore::platform().coreFunctions().restoreScreenSaverSettings();

	delete m_toplevel;
}



bool DemoClient::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == m_toplevel && event->type() == QEvent::Resize)
	{
		m_vncView->setFixedSize(m_toplevel->size());
		return true;
	}

	return QObject::eventFilter(watched, event);
}



void DemoClient::viewDestroyed(QObject* obj)
{
	// prevent double deletion of toplevel widget
	if (m_toplevel == obj)
	{
		m_toplevel = nullptr;
	}

	deleteLater();
}



void DemoClient::resizeToplevelWidget()
{
	if (m_toplevel->windowState() & Qt::WindowFullScreen)
	{
		m_vncView->setFixedSize(m_toplevel->size());
	}
	else
	{
		m_toplevel->resize(m_vncView->sizeHint());
	}
}
