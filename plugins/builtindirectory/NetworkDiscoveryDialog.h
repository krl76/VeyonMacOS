// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>
#include <QHostAddress>
#include <QSet>
#include <QString>
#include <QVector>

class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTcpSocket;

class NetworkDiscoveryDialog : public QDialog
{
	Q_OBJECT
public:
	struct DiscoveredComputer
	{
		QString name;
		QString hostAddress;
		QString macAddress;
	};

	explicit NetworkDiscoveryDialog(const QSet<QString>& existingAddresses, QWidget* parent = nullptr);
	~NetworkDiscoveryDialog() override;

	QVector<DiscoveredComputer> selectedComputers() const;

private Q_SLOTS:
	void toggleScan();
	void selectAll();
	void deselectAll();
	void updateAddButtonState();

private:
	void populateSubnets();
	void startScan();
	void stopScan(const QString& statusText = {});
	void launchNextProbes();
	void probeHost(const QString& ipAddress);
	void onProbeFinished(const QString& ipAddress, bool isVeyonServer, const QString& banner, bool networkBlocked = false);
	void addDiscoveredRow(const QString& ipAddress, const QString& banner);
	void resolveHostnameAsync(int row, const QString& ipAddress);
	static QString lookupMacAddress(const QString& ipAddress);
	static bool parseSubnet(const QString& text, QVector<QString>& outAddresses, const QSet<QString>& localAddresses);

	static constexpr int MaxConcurrentProbes = 24;
	static constexpr int ConnectTimeoutMs = 1500;
	static constexpr int BannerTimeoutMs = 1500;
	static constexpr int MaxHostsPerScan = 1024;

	QSet<QString> m_existingAddresses;
	QSet<QString> m_localAddresses;

	QComboBox* m_subnetCombo{nullptr};
	QSpinBox* m_portSpinBox{nullptr};
	QPushButton* m_scanButton{nullptr};
	QProgressBar* m_progressBar{nullptr};
	QLabel* m_statusLabel{nullptr};
	QTableWidget* m_table{nullptr};
	QPushButton* m_addButton{nullptr};

	QVector<QString> m_pendingHosts;
	int m_nextHostIndex{0};
	int m_activeProbes{0};
	int m_completedProbes{0};
	int m_foundCount{0};
	int m_networkBlockedCount{0};
	int m_port{11100};
	bool m_scanning{false};
	quint64 m_scanGeneration{0};
	QSet<QTcpSocket*> m_activeSockets;
};
