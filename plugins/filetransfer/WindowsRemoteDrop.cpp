// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "WindowsRemoteDrop.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <vector>

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include "Logger.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <exdisp.h>
#include <servprov.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#endif

namespace WindowsRemoteDrop {

QString stagingRootDirectory()
{
	return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::TempLocation) +
						   QStringLiteral("/VeyonDrop"));
}

void pruneOldStagingDirectories()
{
	QDir root(stagingRootDirectory());
	if (root.exists() == false)
	{
		return;
	}

	const QDateTime cutoff = QDateTime::currentDateTime().addSecs(-24 * 3600);
	const auto entries = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
	for (const auto& entry : entries)
	{
		if (entry.lastModified() < cutoff)
		{
			QDir(entry.absoluteFilePath()).removeRecursively();
		}
	}
}

namespace {

bool copyOrMoveEntryToDir(const QString& srcPath, const QString& dstDirPath, bool removeSource)
{
	const QFileInfo srcInfo(srcPath);
	if (srcInfo.exists() == false)
	{
		return false;
	}

	QDir().mkpath(dstDirPath);
	const QString dstPath = QDir(dstDirPath).filePath(srcInfo.fileName());

	if (srcInfo.isDir())
	{
		if (removeSource && QDir().exists(dstPath) == false)
		{
			if (QDir().rename(srcPath, dstPath))
			{
				return true;
			}
		}

		QDir().mkpath(dstPath);
		QDirIterator it(srcPath, QDir::AllEntries | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
		const QDir srcRoot(srcPath);
		bool ok = true;
		while (it.hasNext())
		{
			const QString curPath = it.next();
			const QFileInfo curInfo(curPath);
			const QString rel = srcRoot.relativeFilePath(curPath);
			const QString target = QDir(dstPath).filePath(rel);
			if (curInfo.isDir())
			{
				QDir().mkpath(target);
			}
			else
			{
				QDir().mkpath(QFileInfo(target).absolutePath());
				if (QFile::exists(target))
				{
					QFile::remove(target);
				}
				if (QFile::copy(curPath, target) == false)
				{
					ok = false;
				}
			}
		}
		if (ok && removeSource)
		{
			QDir(srcPath).removeRecursively();
		}
		return ok;
	}

	if (QFile::exists(dstPath))
	{
		QFile::remove(dstPath);
	}

	if (removeSource && QFile::rename(srcPath, dstPath))
	{
		return true;
	}

	if (QFile::copy(srcPath, dstPath))
	{
		if (removeSource)
		{
			QFile::remove(srcPath);
		}
		return true;
	}

	return false;
}

bool moveStagedItemsToDirectory(const QStringList& fullPaths, const QString& dstDir)
{
	bool anyOk = false;
	for (const auto& srcPath : fullPaths)
	{
		if (copyOrMoveEntryToDir(srcPath, dstDir, true))
		{
			anyOk = true;
		}
	}
	return anyOk;
}

#ifdef Q_OS_WIN

QString windowClassName(HWND hwnd)
{
	if (hwnd == nullptr)
	{
		return {};
	}
	wchar_t buf[256] = {};
	const int len = GetClassNameW(hwnd, buf, 255);
	return len > 0 ? QString::fromWCharArray(buf, len) : QString{};
}

bool isDesktopWindow(HWND hwnd)
{
	if (hwnd == nullptr)
	{
		return true;
	}

	const HWND root = GetAncestor(hwnd, GA_ROOT);
	const QString rootClass = windowClassName(root);
	if (rootClass == QStringLiteral("Progman") || rootClass == QStringLiteral("WorkerW"))
	{
		return true;
	}

	const QString cls = windowClassName(hwnd);
	if (cls == QStringLiteral("SHELLDLL_DefView") ||
		(cls == QStringLiteral("SysListView32") && windowClassName(GetParent(hwnd)) == QStringLiteral("SHELLDLL_DefView")))
	{
		return rootClass == QStringLiteral("Progman") || rootClass == QStringLiteral("WorkerW");
	}

	return false;
}

QString queryExplorerFolderPath(HWND rootHwnd)
{
	if (rootHwnd == nullptr || windowClassName(rootHwnd) != QStringLiteral("CabinetWClass"))
	{
		return {};
	}

	// On Windows 11 tabbed File Explorer, the topmost ShellTabWindowClass child is the active tab.
	const HWND activeTabHwnd = FindWindowExW(rootHwnd, nullptr, L"ShellTabWindowClass", nullptr);

	IShellWindows* shellWindows = nullptr;
	HRESULT hr = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL,
								  IID_IShellWindows, reinterpret_cast<void**>(&shellWindows));
	if (FAILED(hr) || shellWindows == nullptr)
	{
		return {};
	}

	QString resultPath;
	long count = 0;
	if (SUCCEEDED(shellWindows->get_Count(&count)))
	{
		for (long i = 0; i < count && resultPath.isEmpty(); ++i)
		{
			VARIANT idx;
			VariantInit(&idx);
			idx.vt = VT_I4;
			idx.lVal = i;

			IDispatch* disp = nullptr;
			if (FAILED(shellWindows->Item(idx, &disp)) || disp == nullptr)
			{
				continue;
			}

			IWebBrowserApp* browser = nullptr;
			if (SUCCEEDED(disp->QueryInterface(IID_IWebBrowserApp, reinterpret_cast<void**>(&browser))) && browser)
			{
				SHANDLE_PTR browserHwndRaw = 0;
				if (SUCCEEDED(browser->get_HWND(&browserHwndRaw)) &&
					reinterpret_cast<HWND>(static_cast<INT_PTR>(browserHwndRaw)) == rootHwnd)
				{
					IServiceProvider* sp = nullptr;
					if (SUCCEEDED(browser->QueryInterface(IID_IServiceProvider, reinterpret_cast<void**>(&sp))) && sp)
					{
						IShellBrowser* shellBrowser = nullptr;
						if (SUCCEEDED(sp->QueryService(SID_STopLevelBrowser, IID_IShellBrowser,
													   reinterpret_cast<void**>(&shellBrowser))) &&
							shellBrowser)
						{
							HWND tabHwnd = nullptr;
							shellBrowser->GetWindow(&tabHwnd);

							const bool matchesTab = (activeTabHwnd == nullptr || tabHwnd == activeTabHwnd);
							if (matchesTab)
							{
								IShellView* shellView = nullptr;
								if (SUCCEEDED(shellBrowser->QueryActiveShellView(&shellView)) && shellView)
								{
									IFolderView* folderView = nullptr;
									if (SUCCEEDED(shellView->QueryInterface(IID_IFolderView,
																			reinterpret_cast<void**>(&folderView))) &&
										folderView)
									{
										IPersistFolder2* persistFolder = nullptr;
										if (SUCCEEDED(folderView->GetFolder(IID_IPersistFolder2,
																			reinterpret_cast<void**>(&persistFolder))) &&
											persistFolder)
										{
											PIDLIST_ABSOLUTE pidl = nullptr;
											if (SUCCEEDED(persistFolder->GetCurFolder(&pidl)) && pidl)
											{
												wchar_t pathBuf[MAX_PATH * 4] = {};
												if (SHGetPathFromIDListW(pidl, pathBuf) && pathBuf[0] != L'\0')
												{
													resultPath = QString::fromWCharArray(pathBuf);
												}
												CoTaskMemFree(pidl);
											}
											persistFolder->Release();
										}
										folderView->Release();
									}
									shellView->Release();
								}
							}
							shellBrowser->Release();
						}
						sp->Release();
					}
				}
				browser->Release();
			}
			disp->Release();
		}
	}

	shellWindows->Release();
	return resultPath;
}

void sendVirtualMouseEvent(LONG screenX, LONG screenY, DWORD flags)
{
	const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
	const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
	const int vw = std::max(2, GetSystemMetrics(SM_CXVIRTUALSCREEN));
	const int vh = std::max(2, GetSystemMetrics(SM_CYVIRTUALSCREEN));

	const LONG normX = static_cast<LONG>(((static_cast<long long>(screenX - vx) * 65535LL) + (vw / 2)) / (vw - 1));
	const LONG normY = static_cast<LONG>(((static_cast<long long>(screenY - vy) * 65535LL) + (vh / 2)) / (vh - 1));

	INPUT input{};
	input.type = INPUT_MOUSE;
	input.mi.dx = normX;
	input.mi.dy = normY;
	input.mi.dwFlags = flags | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
	SendInput(1, &input, sizeof(INPUT));
}

class SyntheticDropSource final : public IDropSource
{
public:
	SyntheticDropSource(LONG targetX, LONG targetY) :
		m_refCount(1),
		m_targetX(targetX),
		m_targetY(targetY),
		m_startTick(GetTickCount64())
	{
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override
	{
		if (ppvObject == nullptr)
		{
			return E_POINTER;
		}
		if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDropSource))
		{
			*ppvObject = static_cast<IDropSource*>(this);
			AddRef();
			return S_OK;
		}
		*ppvObject = nullptr;
		return E_NOINTERFACE;
	}

	ULONG STDMETHODCALLTYPE AddRef() override
	{
		return static_cast<ULONG>(++m_refCount);
	}

	ULONG STDMETHODCALLTYPE Release() override
	{
		const LONG count = --m_refCount;
		if (count == 0)
		{
			delete this;
		}
		return static_cast<ULONG>(count);
	}

	HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL fEscapePressed, DWORD /*grfKeyState*/) override
	{
		if (fEscapePressed)
		{
			return DRAGDROP_S_CANCEL;
		}

		const ULONGLONG elapsed = GetTickCount64() - m_startTick;
		if (m_step == 0)
		{
			m_step = 1;
			// Jiggle cursor by 1px and back onto exact target so OLE fires DragEnter/DragOver.
			sendVirtualMouseEvent(m_targetX + 1, m_targetY, MOUSEEVENTF_MOVE);
			sendVirtualMouseEvent(m_targetX, m_targetY, MOUSEEVENTF_MOVE);
			return S_OK;
		}

		if (elapsed < 90)
		{
			if (m_step == 1 && elapsed >= 35)
			{
				m_step = 2;
				sendVirtualMouseEvent(m_targetX, m_targetY, MOUSEEVENTF_MOVE);
			}
			Sleep(10);
			return S_OK;
		}

		return DRAGDROP_S_DROP;
	}

	HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD dwEffect) override
	{
		m_lastEffect = dwEffect;
		return DRAGDROP_S_USEDEFAULTCURSORS;
	}

	DWORD lastEffect() const
	{
		return m_lastEffect;
	}

private:
	std::atomic<LONG> m_refCount;
	LONG m_targetX;
	LONG m_targetY;
	ULONGLONG m_startTick;
	int m_step{0};
	DWORD m_lastEffect{DROPEFFECT_NONE};
};

IDataObject* createShellDataObject(const QString& stagingDir, const QStringList& fullPaths)
{
	const QString nativeParent = QDir::toNativeSeparators(stagingDir);
	PIDLIST_ABSOLUTE parentPidl = nullptr;
	if (FAILED(SHParseDisplayName(reinterpret_cast<const wchar_t*>(nativeParent.utf16()),
								  nullptr, &parentPidl, 0, nullptr)) ||
		parentPidl == nullptr)
	{
		return nullptr;
	}

	std::vector<PIDLIST_ABSOLUTE> absPidls;
	std::vector<PCUITEMID_CHILD> childPidls;
	absPidls.reserve(static_cast<size_t>(fullPaths.size()));
	childPidls.reserve(static_cast<size_t>(fullPaths.size()));

	for (const auto& path : fullPaths)
	{
		const QString nativeItem = QDir::toNativeSeparators(path);
		PIDLIST_ABSOLUTE itemPidl = nullptr;
		if (SUCCEEDED(SHParseDisplayName(reinterpret_cast<const wchar_t*>(nativeItem.utf16()),
										 nullptr, &itemPidl, 0, nullptr)) &&
			itemPidl != nullptr)
		{
			absPidls.push_back(itemPidl);
			childPidls.push_back(ILFindLastID(itemPidl));
		}
	}

	IDataObject* dataObject = nullptr;
	if (childPidls.empty() == false)
	{
		SHCreateDataObject(parentPidl,
						   static_cast<UINT>(childPidls.size()),
						   childPidls.data(),
						   nullptr,
						   IID_IDataObject,
						   reinterpret_cast<void**>(&dataObject));
	}

	for (auto* pidl : absPidls)
	{
		CoTaskMemFree(pidl);
	}
	CoTaskMemFree(parentPidl);

	return dataObject;
}

bool tryOleDropAtPoint(LONG screenX, LONG screenY, const QString& stagingDir, const QStringList& fullPaths)
{
	IDataObject* dataObject = createShellDataObject(stagingDir, fullPaths);
	if (dataObject == nullptr)
	{
		vWarning() << "WindowsRemoteDrop: failed to create shell IDataObject";
		return false;
	}

	// Create a tiny invisible layered helper window at the target point so the initial
	// synthetic MOUSEEVENTF_LEFTDOWN does not send a spurious click to the target app.
	static const wchar_t* kHelperClass = L"VeyonRemoteDropHelper";
	WNDCLASSW wc{};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = kHelperClass;
	RegisterClassW(&wc);

	HWND helperHwnd = CreateWindowExW(
		WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
		kHelperClass,
		L"",
		WS_POPUP,
		screenX - 1, screenY - 1, 3, 3,
		nullptr, nullptr, wc.hInstance, nullptr);

	if (helperHwnd)
	{
		SetLayeredWindowAttributes(helperHwnd, 0, 1, LWA_ALPHA);
		ShowWindow(helperHwnd, SW_SHOWNOACTIVATE);
		UpdateWindow(helperHwnd);
	}

	sendVirtualMouseEvent(screenX, screenY, MOUSEEVENTF_MOVE);
	sendVirtualMouseEvent(screenX, screenY, MOUSEEVENTF_LEFTDOWN);

	// Let helperHwnd absorb the synthetic WM_LBUTTONDOWN before hiding it
	if (helperHwnd)
	{
		Sleep(15);
		MSG msg{};
		while (PeekMessageW(&msg, helperHwnd, 0, 0, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
		ShowWindow(helperHwnd, SW_HIDE);
		Sleep(15);
	}

	auto* dropSource = new SyntheticDropSource(screenX, screenY);
	DWORD dwEffect = DROPEFFECT_NONE;
	const HRESULT hr = DoDragDrop(dataObject, dropSource, DROPEFFECT_COPY | DROPEFFECT_LINK, &dwEffect);

	sendVirtualMouseEvent(screenX, screenY, MOUSEEVENTF_LEFTUP);

	if (helperHwnd)
	{
		DestroyWindow(helperHwnd);
	}

	const bool accepted = (hr == DRAGDROP_S_DROP && dwEffect != DROPEFFECT_NONE);
	vInfo() << "WindowsRemoteDrop: DoDragDrop hr=" << QString::number(static_cast<unsigned long>(hr), 16)
			<< "dwEffect=" << dwEffect << "lastFeedback=" << dropSource->lastEffect()
			<< "accepted=" << accepted;

	dropSource->Release();
	dataObject->Release();
	return accepted;
}

bool tryLegacyWmDropFiles(HWND targetHwnd, LONG screenX, LONG screenY, const QStringList& fullPaths)
{
	HWND dropHwnd = targetHwnd;
	while (dropHwnd != nullptr)
	{
		if ((GetWindowLongPtrW(dropHwnd, GWL_EXSTYLE) & WS_EX_ACCEPTFILES) != 0)
		{
			break;
		}
		dropHwnd = GetParent(dropHwnd);
	}

	if (dropHwnd == nullptr)
	{
		return false;
	}

	size_t totalChars = 1; // trailing extra null
	std::vector<std::wstring> widePaths;
	widePaths.reserve(static_cast<size_t>(fullPaths.size()));
	for (const auto& p : fullPaths)
	{
		const QString native = QDir::toNativeSeparators(p);
		std::wstring w(reinterpret_cast<const wchar_t*>(native.utf16()), static_cast<size_t>(native.size()));
		totalChars += w.size() + 1;
		widePaths.push_back(std::move(w));
	}

	const SIZE_T totalBytes = sizeof(DROPFILES) + totalChars * sizeof(wchar_t);
	HGLOBAL hGlobal = GlobalAlloc(GHND, totalBytes);
	if (hGlobal == nullptr)
	{
		return false;
	}

	auto* df = static_cast<DROPFILES*>(GlobalLock(hGlobal));
	if (df == nullptr)
	{
		GlobalFree(hGlobal);
		return false;
	}

	POINT clientPt{screenX, screenY};
	ScreenToClient(dropHwnd, &clientPt);
	df->pFiles = sizeof(DROPFILES);
	df->pt = clientPt;
	df->fNC = FALSE;
	df->fWide = TRUE;

	auto* dst = reinterpret_cast<wchar_t*>(reinterpret_cast<char*>(df) + sizeof(DROPFILES));
	for (const auto& w : widePaths)
	{
		std::memcpy(dst, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
		dst += w.size() + 1;
	}
	*dst = L'\0';

	GlobalUnlock(hGlobal);

	if (PostMessageW(dropHwnd, WM_DROPFILES, reinterpret_cast<WPARAM>(hGlobal), 0) == FALSE)
	{
		GlobalFree(hGlobal);
		return false;
	}

	vInfo() << "WindowsRemoteDrop: posted WM_DROPFILES to hwnd" << dropHwnd;
	return true;
}

#endif // Q_OS_WIN

} // namespace

bool performDrop(const QPoint& fbPos,
				 const QString& stagingDir,
				 const QStringList& topLevelItems,
				 QString* outSummary)
{
	pruneOldStagingDirectories();

	QDir stage(stagingDir);
	if (stage.exists() == false)
	{
		return false;
	}

	QStringList fullPaths;
	if (topLevelItems.isEmpty() == false)
	{
		for (const auto& name : topLevelItems)
		{
			const QString candidate = stage.filePath(name);
			if (QFileInfo::exists(candidate))
			{
				fullPaths.append(candidate);
			}
		}
	}

	if (fullPaths.isEmpty())
	{
		const auto entries = stage.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
		for (const auto& entry : entries)
		{
			fullPaths.append(entry.absoluteFilePath());
		}
	}

	if (fullPaths.isEmpty())
	{
		return false;
	}

	const QString desktopDir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);

#ifdef Q_OS_WIN
	const HRESULT oleHr = OleInitialize(nullptr);
	const bool shouldUninitOle = SUCCEEDED(oleHr);

	const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
	const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
	const LONG screenX = vx + fbPos.x();
	const LONG screenY = vy + fbPos.y();

	POINT pt{screenX, screenY};
	HWND targetHwnd = WindowFromPoint(pt);
	HWND rootHwnd = targetHwnd ? GetAncestor(targetHwnd, GA_ROOT) : nullptr;

	vInfo() << "WindowsRemoteDrop: fbPos=" << fbPos << "screen=" << screenX << screenY
			<< "hwnd=" << targetHwnd << "class=" << windowClassName(targetHwnd)
			<< "rootClass=" << windowClassName(rootHwnd);

	bool done = false;

	// 1. Desktop hit -> move straight to Desktop
	if (isDesktopWindow(targetHwnd))
	{
		done = moveStagedItemsToDirectory(fullPaths, desktopDir);
		if (done)
		{
			stage.removeRecursively();
			const QString nativeDesktop = QDir::toNativeSeparators(desktopDir);
			SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, nativeDesktop.utf16(), nullptr);
			if (outSummary)
			{
				*outSummary = desktopDir;
			}
		}
	}

	// 2. File Explorer window hit -> query active folder path via IShellWindows and move straight in
	if (done == false && rootHwnd != nullptr && windowClassName(rootHwnd) == QStringLiteral("CabinetWClass"))
	{
		const QString explorerDir = queryExplorerFolderPath(rootHwnd);
		if (explorerDir.isEmpty() == false && QDir(explorerDir).exists())
		{
			done = moveStagedItemsToDirectory(fullPaths, explorerDir);
			if (done)
			{
				stage.removeRecursively();
				const QString nativeDir = QDir::toNativeSeparators(explorerDir);
				SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, nativeDir.utf16(), nullptr);
				if (outSummary)
				{
					*outSummary = explorerDir;
				}
			}
		}
	}

	// 3. Any other Windows app (Chrome, Edge, VS Code, Unity, Word, Telegram, etc.) -> OLE DoDragDrop
	if (done == false)
	{
		done = tryOleDropAtPoint(screenX, screenY, stagingDir, fullPaths);
		if (done && outSummary)
		{
			*outSummary = windowClassName(rootHwnd);
		}
	}

	// 4. Legacy Win32 WM_DROPFILES fallback
	if (done == false && targetHwnd != nullptr)
	{
		done = tryLegacyWmDropFiles(targetHwnd, screenX, screenY, fullPaths);
		if (done && outSummary)
		{
			*outSummary = windowClassName(rootHwnd);
		}
	}

	// 5. Ultimate safety fallback: move to Desktop so teacher's files are never lost
	if (done == false)
	{
		done = moveStagedItemsToDirectory(fullPaths, desktopDir);
		if (done)
		{
			stage.removeRecursively();
			const QString nativeDesktop = QDir::toNativeSeparators(desktopDir);
			SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, nativeDesktop.utf16(), nullptr);
			if (outSummary)
			{
				*outSummary = desktopDir;
			}
		}
	}

	if (shouldUninitOle)
	{
		OleUninitialize();
	}

	return done;
#else
	Q_UNUSED(fbPos)
	const bool ok = moveStagedItemsToDirectory(fullPaths, desktopDir);
	if (ok)
	{
		stage.removeRecursively();
		if (outSummary)
		{
			*outSummary = desktopDir;
		}
	}
	return ok;
#endif
}

} // namespace WindowsRemoteDrop
