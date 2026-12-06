// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QPoint>
#include <QString>
#include <QStringList>

namespace WindowsRemoteDrop {

QString stagingRootDirectory();

void pruneOldStagingDirectories();

// Performs an OS-level drop of staged top-level items (relative names inside stagingDir)
// at the remote framebuffer coordinate fbPos.
// - If fbPos is over an open File Explorer folder (Win10/Win11), moves items directly into that folder.
// - If fbPos is over the Windows Desktop, moves items directly to Desktop.
// - Otherwise synthesizes an OLE DoDragDrop (and WM_DROPFILES fallback) into the target app under fbPos.
// - If the target rejects drops, falls back to moving items to Desktop so files are never lost.
bool performDrop(const QPoint& fbPos,
				 const QString& stagingDir,
				 const QStringList& topLevelItems,
				 QString* outSummary = nullptr);

} // namespace WindowsRemoteDrop
