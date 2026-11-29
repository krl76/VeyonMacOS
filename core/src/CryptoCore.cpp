// SPDX-FileCopyrightText: 2017-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPluginLoader>
#include <QRandomGenerator>

#include "CryptoCore.h"

#ifdef Q_OS_MACOS
namespace {

QString bundledQcaOsslPluginPath()
{
	if (QCoreApplication::instance() == nullptr)
	{
		return {};
	}

	const auto candidate = QDir::cleanPath(
		QCoreApplication::applicationDirPath() + QStringLiteral("/../PlugIns/crypto/libqca-ossl.dylib"));
	return QFileInfo::exists(candidate) ? candidate : QString();
}

QCA::MemoryMode prepareBundledQcaEnvironment()
{
	const auto pluginPath = bundledQcaOsslPluginPath();
	if (pluginPath.isEmpty() == false)
	{
		// Prevent QCA from scanning system/Homebrew plugin directories whose plugins
		// may link against a different QtCore framework on the host machine.
		qputenv("QCA_NO_PLUGINS", "1");

		if (qEnvironmentVariableIsEmpty("OPENSSL_MODULES"))
		{
			const auto frameworksDir = QDir::cleanPath(
				QCoreApplication::applicationDirPath() + QStringLiteral("/../Frameworks"));
			qputenv("OPENSSL_MODULES", QFile::encodeName(frameworksDir));
		}
	}

	return QCA::Practical;
}

}
#endif

CryptoCore::CryptoCore() :
#ifdef Q_OS_MACOS
	m_qcaInitializer(prepareBundledQcaEnvironment()),
#else
	m_qcaInitializer(),
#endif
	m_defaultPrivateKey()
{
#ifdef Q_OS_MACOS
	const auto pluginPath = bundledQcaOsslPluginPath();
	if (pluginPath.isEmpty() == false)
	{
		QPluginLoader loader(pluginPath);
		if (auto* plugin = qobject_cast<QCAPlugin*>(loader.instance()))
		{
			if (auto* provider = plugin->createProvider())
			{
				QCA::insertProvider(provider);
			}
		}
		else
		{
			vWarning() << "Failed to load bundled QCA plugin" << pluginPath << loader.errorString();
		}
	}
#endif

	const auto features = QCA::supportedFeatures();

	vDebug() << "CryptoCore instance created - features supported by QCA" << qcaVersionStr() << features;

	if (features.contains(QStringLiteral("rsa")) == false)
	{
		qFatal("CryptoCore: RSA not supported! Please install a QCA plugin which provides RSA support "
			   "(e.g. packages such as libqca-qt5-2-plugins or qca-qt5-ossl).");
	}

	m_defaultPrivateKey = PrivateKey::fromPEMFile(QStringLiteral(":/core/default-pkey.pem"));
}



CryptoCore::~CryptoCore()
{
	vDebug();
}



QByteArray CryptoCore::generateChallenge()
{
	static_assert(ChallengeSize % sizeof(quint32) == 0);

	using ChallengeWords = std::array<quint32, ChallengeSize / sizeof(quint32)>;

	ChallengeWords challenge{};
	QRandomGenerator::system()->fillRange(challenge.data(), challenge.size());

	return QByteArray(reinterpret_cast<const char*>(challenge.data()), ChallengeSize);
}



QString CryptoCore::encryptPassword(const PlaintextPassword& password) const
{
	return QString::fromLatin1(m_defaultPrivateKey.toPublicKey().encrypt(password, DefaultEncryptionAlgorithm).toByteArray().toHex());
}



CryptoCore::PlaintextPassword CryptoCore::decryptPassword(const QString& encryptedPassword) const
{
	PlaintextPassword decryptedPassword;

	if (PrivateKey(m_defaultPrivateKey).decrypt(QByteArray::fromHex(encryptedPassword.toUtf8()), &decryptedPassword, DefaultEncryptionAlgorithm))
	{
		return decryptedPassword;
	}

	vCritical() << "failed to decrypt password!";

	return {};
}
