include(BuildVeyonPlugin)

build_veyon_plugin(filetransfer
	NAME FileTransfer
	SOURCES
	FileTransferPlugin.cpp
	FileTransferPlugin.h
	FileCollection.h
	FileCollectController.h
	FileCollectController.cpp
	FileCollectDialog.ui
	FileCollectDialog.h
	FileCollectDialog.cpp
	FileCollectTreeModel.h
	FileCollectTreeModel.cpp
	FileCollectWorker.h
	FileCollectWorker.cpp
	FileManagerWindow.h
	FileManagerWindow.cpp
	FileTransferConfiguration.h
	FileTransferConfigurationPage.cpp
	FileTransferConfigurationPage.h
	FileTransferConfigurationPage.ui
	FileTransferController.cpp
	FileTransferController.h
	FileTransferListModel.cpp
	FileTransferListModel.h
	FileTransferDialog.cpp
	FileTransferDialog.h
	FileTransferDialog.ui
	FileTransferUserConfiguration.h
	FileReadThread.cpp
	FileReadThread.h
	ProgressItemDelegate.cpp
	ProgressItemDelegate.h
	RemoteFileSystemWorker.cpp
	RemoteFileSystemWorker.h
	WindowsRemoteDrop.cpp
	WindowsRemoteDrop.h
	filetransfer.qrc
	)

set_source_files_properties(WindowsRemoteDrop.cpp PROPERTIES
	SKIP_UNITY_BUILD_INCLUSION TRUE
	SKIP_PRECOMPILE_HEADERS TRUE
	)

if(VEYON_BUILD_WINDOWS)
	target_link_libraries(filetransfer PRIVATE -lole32 -loleaut32 -lshell32 -luuid)
endif()
