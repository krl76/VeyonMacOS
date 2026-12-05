// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostInfo>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTableWidget>
#include <QTcpSocket>
#include <QTimer>
#include <QVBoxLayout>

#include "NetworkDiscoveryDialog.h"
#include "PlatformNetworkFunctions.h"
#include "VeyonConfiguration.h"
#include "VeyonCore.h"

namespace {

bool isRussianLocale()
{
	return QLocale().language() == QLocale::Russian;
}

QString localizedText(const QString& en, const QString& ru)
{
	return isRussianLocale() ? ru : en;
}

#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
QString normalizeMacAddress(const QString& rawMac)
{
	const auto parts = rawMac.trimmed().split(QLatin1Char(':'));
	if (parts.size() != 6)
	{
		return rawMac.trimmed().toLower();
	}

	QStringList padded;
	padded.reserve(6);
	for (const auto& part : parts)
	{
		padded.append(part.rightJustified(2, QLatin1Char('0')).toLower());
	}
	return padded.join(QLatin1Char(':'));
}
#endif

}


NetworkDiscoveryDialog::NetworkDiscoveryDialog(const QSet<QString>& existingAddresses, QWidget* parent) :
	QDialog(parent),
	m_existingAddresses(existingAddresses),
	m_port(VeyonCore::config().veyonServerPort())
{
	setWindowTitle(localizedText(
		QStringLiteral("Scan local network for Veyon computers"),
		QStringLiteral("Поиск компьютеров Veyon в локальной сети")));
	resize(720, 460);

	auto* mainLayout = new QVBoxLayout(this);

	// Top controls bar: Subnet + Port + Scan button
	auto* controlsLayout = new QHBoxLayout();

	auto* subnetLabel = new QLabel(localizedText(QStringLiteral("Subnet:"), QStringLiteral("Подсеть:")), this);
	m_subnetCombo = new QComboBox(this);
	m_subnetCombo->setEditable(true);
	m_subnetCombo->setMinimumWidth(240);
	m_subnetCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

	auto* portLabel = new QLabel(localizedText(QStringLiteral("Port:"), QStringLiteral("Порт:")), this);
	m_portSpinBox = new QSpinBox(this);
	m_portSpinBox->setRange(1, 65535);
	m_portSpinBox->setValue(m_port);

	m_scanButton = new QPushButton(localizedText(QStringLiteral("Scan"), QStringLiteral("Сканировать")), this);
	m_scanButton->setIcon(QIcon(QStringLiteral(":/core/edit-find.png")));

	controlsLayout->addWidget(subnetLabel);
	controlsLayout->addWidget(m_subnetCombo);
	controlsLayout->addWidget(portLabel);
	controlsLayout->addWidget(m_portSpinBox);
	controlsLayout->addWidget(m_scanButton);
	mainLayout->addLayout(controlsLayout);

	// Progress & status
	m_progressBar = new QProgressBar(this);
	m_progressBar->setRange(0, 100);
	m_progressBar->setValue(0);
	m_statusLabel = new QLabel(localizedText(
		QStringLiteral("Ready to scan local network."),
		QStringLiteral("Готово к сканированию локальной сети.")), this);
	m_statusLabel->setWordWrap(true);

	mainLayout->addWidget(m_progressBar);
	mainLayout->addWidget(m_statusLabel);

	// Discovered computers table
	m_table = new QTableWidget(0, 4, this);
	m_table->setHorizontalHeaderLabels({
		localizedText(QStringLiteral("Name"), QStringLiteral("Имя")),
		localizedText(QStringLiteral("Host address/IP"), QStringLiteral("Адрес хоста/IP")),
		localizedText(QStringLiteral("MAC address"), QStringLiteral("MAC-адрес")),
		localizedText(QStringLiteral("Status"), QStringLiteral("Статус"))
	});
	m_table->verticalHeader()->setVisible(false);
	m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
	mainLayout->addWidget(m_table, 1);

	// Bottom buttons
	auto* bottomLayout = new QHBoxLayout();
	auto* selectAllButton = new QPushButton(localizedText(QStringLiteral("Select all"), QStringLiteral("Выбрать все")), this);
	auto* deselectAllButton = new QPushButton(localizedText(QStringLiteral("Deselect all"), QStringLiteral("Снять выбор")), this);

	m_addButton = new QPushButton(localizedText(QStringLiteral("Add selected"), QStringLiteral("Добавить выбранные")), this);
	m_addButton->setDefault(true);
	m_addButton->setEnabled(false);

	auto* cancelButton = new QPushButton(localizedText(QStringLiteral("Cancel"), QStringLiteral("Отмена")), this);

	bottomLayout->addWidget(selectAllButton);
	bottomLayout->addWidget(deselectAllButton);
	bottomLayout->addStretch();
	bottomLayout->addWidget(cancelButton);
	bottomLayout->addWidget(m_addButton);
	mainLayout->addLayout(bottomLayout);

	connect(m_scanButton, &QPushButton::clicked, this, &NetworkDiscoveryDialog::toggleScan);
	connect(selectAllButton, &QPushButton::clicked, this, &NetworkDiscoveryDialog::selectAll);
	connect(deselectAllButton, &QPushButton::clicked, this, &NetworkDiscoveryDialog::deselectAll);
	connect(m_addButton, &QPushButton::clicked, this, &QDialog::accept);
	connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
	connect(m_table, &QTableWidget::itemChanged, this, &NetworkDiscoveryDialog::updateAddButtonState);

	populateSubnets();

	// Automatically start scanning as soon as the dialog opens
	if (m_subnetCombo->count() > 0)
	{
		QTimer::singleShot(50, this, &NetworkDiscoveryDialog::startScan);
	}
}



NetworkDiscoveryDialog::~NetworkDiscoveryDialog()
{
	stopScan();
}



QVector<NetworkDiscoveryDialog::DiscoveredComputer> NetworkDiscoveryDialog::selectedComputers() const
{
	QVector<DiscoveredComputer> result;
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		auto* nameItem = m_table->item(row, 0);
		auto* ipItem = m_table->item(row, 1);
		auto* macItem = m_table->item(row, 2);
		if (nameItem && ipItem && nameItem->checkState() == Qt::Checked)
		{
			DiscoveredComputer comp;
			comp.name = nameItem->text().trimmed();
			comp.hostAddress = ipItem->text().trimmed();
			comp.macAddress = macItem ? macItem->text().trimmed() : QString();
			if (comp.name.isEmpty())
			{
				comp.name = comp.hostAddress;
			}
			result.append(comp);
		}
	}
	return result;
}



void NetworkDiscoveryDialog::populateSubnets()
{
	m_subnetCombo->clear();
	m_localAddresses.clear();

	const auto defaultInterface = VeyonCore::platform().networkFunctions().defaultRouteNetworkInterface();
	const auto defaultInterfaceName = defaultInterface.isValid() ? defaultInterface.name() : QString();

	QStringList entries;
	QString defaultEntry;

	const auto interfaces = QNetworkInterface::allInterfaces();
	for (const auto& iface : interfaces)
	{
		if (iface.flags().testFlag(QNetworkInterface::IsUp) == false ||
			iface.flags().testFlag(QNetworkInterface::IsRunning) == false ||
			iface.flags().testFlag(QNetworkInterface::IsLoopBack))
		{
			continue;
		}

		for (const auto& addrEntry : iface.addressEntries())
		{
			const auto ip = addrEntry.ip();
			if (ip.protocol() != QAbstractSocket::IPv4Protocol || ip.isLoopback() || ip.isLinkLocal())
			{
				continue;
			}

			m_localAddresses.insert(ip.toString());

			int prefixLen = addrEntry.prefixLength();
			// Clamp very large subnets (e.g. /16 or /8) to /24 around this host for fast LAN discovery
			if (prefixLen < 24 || prefixLen > 30)
			{
				prefixLen = 24;
			}

			const quint32 ipInt = ip.toIPv4Address();
			const quint32 mask = prefixLen == 0 ? 0u : (~0u << (32 - prefixLen));
			const QHostAddress networkAddr(ipInt & mask);
			const auto cidr = QStringLiteral("%1/%2 (%3)").arg(networkAddr.toString()).arg(prefixLen).arg(iface.name());

			if (iface.name() == defaultInterfaceName && defaultEntry.isEmpty())
			{
				defaultEntry = cidr;
			}
			else if (entries.contains(cidr) == false)
			{
				entries.append(cidr);
			}
		}
	}

	if (defaultEntry.isEmpty() == false)
	{
		m_subnetCombo->addItem(defaultEntry);
	}
	for (const auto& entry : entries)
	{
		m_subnetCombo->addItem(entry);
	}
}



void NetworkDiscoveryDialog::toggleScan()
{
	if (m_scanning)
	{
		stopScan(localizedText(
			QStringLiteral("Scan stopped. Found %1 Veyon computer(s).").arg(m_foundCount),
			QStringLiteral("Сканирование остановлено. Найдено компьютеров Veyon: %1.").arg(m_foundCount)));
	}
	else
	{
		startScan();
	}
}



void NetworkDiscoveryDialog::selectAll()
{
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		if (auto* item = m_table->item(row, 0))
		{
			item->setCheckState(Qt::Checked);
		}
	}
	updateAddButtonState();
}



void NetworkDiscoveryDialog::deselectAll()
{
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		if (auto* item = m_table->item(row, 0))
		{
			item->setCheckState(Qt::Unchecked);
		}
	}
	updateAddButtonState();
}



void NetworkDiscoveryDialog::updateAddButtonState()
{
	bool anyChecked = false;
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		if (auto* item = m_table->item(row, 0); item && item->checkState() == Qt::Checked)
		{
			anyChecked = true;
			break;
		}
	}
	m_addButton->setEnabled(anyChecked);
}



bool NetworkDiscoveryDialog::parseSubnet(const QString& text, QVector<QString>& outAddresses, const QSet<QString>& localAddresses)
{
	outAddresses.clear();

	// Strip optional interface label like "192.168.1.0/24 (en0)"
	const auto cleaned = text.trimmed().split(QLatin1Char(' ')).first();
	const auto parts = cleaned.split(QLatin1Char('/'));

	QHostAddress baseAddr;
	int prefixLen = 24;

	if (parts.size() == 2)
	{
		if (baseAddr.setAddress(parts[0]) == false || baseAddr.protocol() != QAbstractSocket::IPv4Protocol)
		{
			return false;
		}
		bool ok = false;
		prefixLen = parts[1].toInt(&ok);
		if (ok == false || prefixLen < 22 || prefixLen > 32)
		{
			return false;
		}
	}
	else if (parts.size() == 1)
	{
		if (baseAddr.setAddress(parts[0]) == false || baseAddr.protocol() != QAbstractSocket::IPv4Protocol)
		{
			return false;
		}
		prefixLen = 32;
	}
	else
	{
		return false;
	}

	const quint32 ipInt = baseAddr.toIPv4Address();
	if (prefixLen == 32)
	{
		outAddresses.append(baseAddr.toString());
		return true;
	}

	const quint32 mask = ~0u << (32 - prefixLen);
	const quint32 network = ipInt & mask;
	const quint32 broadcast = network | (~mask);

	if (broadcast <= network + 1)
	{
		return false;
	}

	const quint32 hostCount = broadcast - network - 1;
	if (hostCount > static_cast<quint32>(MaxHostsPerScan))
	{
		return false;
	}

	outAddresses.reserve(static_cast<int>(hostCount));
	for (quint32 addr = network + 1; addr < broadcast; ++addr)
	{
		const auto ipStr = QHostAddress(addr).toString();
		if (localAddresses.contains(ipStr) == false)
		{
			outAddresses.append(ipStr);
		}
	}

	return outAddresses.isEmpty() == false;
}



void NetworkDiscoveryDialog::startScan()
{
	stopScan();

	m_port = m_portSpinBox->value();

	if (parseSubnet(m_subnetCombo->currentText(), m_pendingHosts, m_localAddresses) == false)
	{
		QMessageBox::warning(this, windowTitle(), localizedText(
			QStringLiteral("Invalid subnet format. Use CIDR notation such as 192.168.1.0/24 (prefix /22 to /32)."),
			QStringLiteral("Неверный формат подсети. Используйте CIDR, например 192.168.1.0/24 (маска от /22 до /32).")));
		return;
	}

	m_table->setRowCount(0);
	m_nextHostIndex = 0;
	m_activeProbes = 0;
	m_completedProbes = 0;
	m_foundCount = 0;
	m_networkBlockedCount = 0;
	m_scanning = true;
	++m_scanGeneration;

	m_progressBar->setRange(0, m_pendingHosts.size());
	m_progressBar->setValue(0);
	m_subnetCombo->setEnabled(false);
	m_portSpinBox->setEnabled(false);
	m_scanButton->setText(localizedText(QStringLiteral("Stop"), QStringLiteral("Стоп")));
	m_addButton->setEnabled(false);

	m_statusLabel->setText(localizedText(
		QStringLiteral("Scanning %1 hosts on port %2...").arg(m_pendingHosts.size()).arg(m_port),
		QStringLiteral("Сканирование %1 адресов на порту %2...").arg(m_pendingHosts.size()).arg(m_port)));

	launchNextProbes();
}



void NetworkDiscoveryDialog::stopScan(const QString& statusText)
{
	m_scanning = false;

	const auto sockets = m_activeSockets;
	m_activeSockets.clear();
	for (auto* socket : sockets)
	{
		socket->disconnect(this);
		socket->abort();
		socket->deleteLater();
	}

	m_activeProbes = 0;
	m_subnetCombo->setEnabled(true);
	m_portSpinBox->setEnabled(true);
	m_scanButton->setText(localizedText(QStringLiteral("Scan"), QStringLiteral("Сканировать")));

	if (statusText.isEmpty() == false)
	{
		m_statusLabel->setText(statusText);
	}
}



void NetworkDiscoveryDialog::launchNextProbes()
{
	while (m_scanning && m_activeProbes < MaxConcurrentProbes && m_nextHostIndex < m_pendingHosts.size())
	{
		const auto ip = m_pendingHosts[m_nextHostIndex++];
		probeHost(ip);
	}
}



void NetworkDiscoveryDialog::probeHost(const QString& ipAddress)
{
	++m_activeProbes;

	auto* socket = new QTcpSocket(this);
	m_activeSockets.insert(socket);

	const auto generation = m_scanGeneration;
	auto* timer = new QTimer(socket);
	timer->setSingleShot(true);

	auto finish = [this, socket, timer, ipAddress, generation](bool isVeyon, const QString& banner, bool networkBlocked = false) {
		if (generation != m_scanGeneration || m_activeSockets.contains(socket) == false)
		{
			return;
		}
		timer->stop();
		m_activeSockets.remove(socket);
		socket->disconnect(this);
		socket->abort();
		socket->deleteLater();
		onProbeFinished(ipAddress, isVeyon, banner, networkBlocked);
	};

	connect(timer, &QTimer::timeout, this, [finish]() {
		finish(false, {});
	});

	connect(socket, &QTcpSocket::connected, this, [timer]() {
		// Wait briefly for the Veyon/RFB server greeting ("RFB 003.008\n")
		timer->start(BannerTimeoutMs);
	});

	connect(socket, &QTcpSocket::readyRead, this, [socket, finish]() {
		const auto data = socket->read(32);
		if (data.startsWith("RFB "))
		{
			finish(true, QString::fromLatin1(data).trimmed());
		}
		else
		{
			finish(false, {});
		}
	});

	connect(socket, &QTcpSocket::errorOccurred, this, [socket, finish](QAbstractSocket::SocketError err) {
		const bool blocked = (err == QAbstractSocket::NetworkError ||
							  err == QAbstractSocket::SocketAccessError ||
							  socket->errorString().contains(QStringLiteral("No route to host"), Qt::CaseInsensitive) ||
							  socket->errorString().contains(QStringLiteral("Permission denied"), Qt::CaseInsensitive));
		finish(false, {}, blocked);
	});

	timer->start(ConnectTimeoutMs);
	socket->connectToHost(ipAddress, static_cast<quint16>(m_port));
}



void NetworkDiscoveryDialog::onProbeFinished(const QString& ipAddress, bool isVeyonServer, const QString& banner, bool networkBlocked)
{
	--m_activeProbes;
	++m_completedProbes;
	if (networkBlocked)
	{
		++m_networkBlockedCount;
	}
	m_progressBar->setValue(m_completedProbes);

	if (isVeyonServer)
	{
		++m_foundCount;
		addDiscoveredRow(ipAddress, banner);
	}

	if (m_completedProbes >= m_pendingHosts.size())
	{
		if (m_foundCount == 0 && m_networkBlockedCount > m_pendingHosts.size() / 2)
		{
			stopScan(localizedText(
				QStringLiteral("Local network access appears blocked by macOS or VPN! Check System Settings → Privacy & Security → Local Network and enable Veyon Configurator, or check VPN LAN settings."),
				QStringLiteral("Доступ к локальной сети заблокирован macOS или VPN! Откройте Системные настройки → Конфиденциальность и безопасность → Локальная сеть и включите Veyon Configurator (или проверьте настройки VPN).")));
		}
		else if (m_foundCount == 0)
		{
			stopScan(localizedText(
				QStringLiteral("Scan complete. No Veyon servers found on port %1. Make sure Veyon Service is running on student PCs and Windows Firewall allows port %1.").arg(m_port),
				QStringLiteral("Сканирование завершено. Компьютеры с Veyon на порту %1 не найдены. Убедитесь, что на Windows запущена служба Veyon Service, порт %1 открыт в брандмауэре, и ПК находятся в этой же подсети.").arg(m_port)));
		}
		else
		{
			stopScan(localizedText(
				QStringLiteral("Scan complete. Found %1 Veyon computer(s).").arg(m_foundCount),
				QStringLiteral("Сканирование завершено. Найдено компьютеров Veyon: %1.").arg(m_foundCount)));
		}
		return;
	}

	m_statusLabel->setText(localizedText(
		QStringLiteral("Scanning... %1 / %2 (found: %3)").arg(m_completedProbes).arg(m_pendingHosts.size()).arg(m_foundCount),
		QStringLiteral("Сканирование... %1 / %2 (найдено: %3)").arg(m_completedProbes).arg(m_pendingHosts.size()).arg(m_foundCount)));

	launchNextProbes();
}



void NetworkDiscoveryDialog::addDiscoveredRow(const QString& ipAddress, const QString& banner)
{
	const bool alreadyExists = m_existingAddresses.contains(ipAddress);
	const auto macAddress = lookupMacAddress(ipAddress);

	const int row = m_table->rowCount();
	m_table->insertRow(row);

	auto* nameItem = new QTableWidgetItem(ipAddress);
	nameItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
	nameItem->setCheckState(alreadyExists ? Qt::Unchecked : Qt::Checked);

	auto* ipItem = new QTableWidgetItem(ipAddress);
	ipItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

	auto* macItem = new QTableWidgetItem(macAddress);
	macItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);

	const auto statusText = alreadyExists
		? localizedText(QStringLiteral("Already added (%1)").arg(banner),
						QStringLiteral("Уже добавлен (%1)").arg(banner))
		: QStringLiteral("Veyon (%1)").arg(banner);
	auto* statusItem = new QTableWidgetItem(statusText);
	statusItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);

	m_table->setItem(row, 0, nameItem);
	m_table->setItem(row, 1, ipItem);
	m_table->setItem(row, 2, macItem);
	m_table->setItem(row, 3, statusItem);

	updateAddButtonState();
	resolveHostnameAsync(row, ipAddress);
}



void NetworkDiscoveryDialog::resolveHostnameAsync(int row, const QString& ipAddress)
{
	const auto generation = m_scanGeneration;
	QHostInfo::lookupHost(ipAddress, this, [this, row, ipAddress, generation](const QHostInfo& info) {
		if (generation != m_scanGeneration || row >= m_table->rowCount())
		{
			return;
		}
		if (info.error() == QHostInfo::NoError && info.hostName().isEmpty() == false && info.hostName() != ipAddress)
		{
			auto shortName = info.hostName();
			if (shortName.endsWith(QStringLiteral(".local"), Qt::CaseInsensitive))
			{
				shortName.chop(6);
			}
			else if (const int dotIdx = shortName.indexOf(QLatin1Char('.')); dotIdx > 0)
			{
				shortName = shortName.left(dotIdx);
			}

			if (auto* nameItem = m_table->item(row, 0); nameItem && nameItem->text() == ipAddress)
			{
				nameItem->setText(shortName);
			}
		}
	});
}



QString NetworkDiscoveryDialog::lookupMacAddress(const QString& ipAddress)
{
#if defined(Q_OS_MACOS)
	QProcess arp;
	arp.start(QStringLiteral("/usr/sbin/arp"), {QStringLiteral("-n"), ipAddress});
	if (arp.waitForFinished(300))
	{
		const auto output = QString::fromUtf8(arp.readAllStandardOutput());
		static const QRegularExpression macRX(QStringLiteral("at\\s+([0-9a-fA-F]{1,2}(?::[0-9a-fA-F]{1,2}){5})\\s+on"));
		const auto match = macRX.match(output);
		if (match.hasMatch())
		{
			return normalizeMacAddress(match.captured(1));
		}
	}
#elif defined(Q_OS_LINUX)
	QFile arpFile(QStringLiteral("/proc/net/arp"));
	if (arpFile.open(QFile::ReadOnly))
	{
		const auto lines = QString::fromUtf8(arpFile.readAll()).split(QLatin1Char('\n'));
		for (const auto& line : lines)
		{
			const auto cols = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
			if (cols.size() >= 4 && cols[0] == ipAddress && cols[3] != QStringLiteral("00:00:00:00:00:00"))
			{
				return normalizeMacAddress(cols[3]);
			}
		}
	}
#endif
	return {};
}
