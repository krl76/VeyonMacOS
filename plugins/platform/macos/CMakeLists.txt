include(BuildVeyonPlugin)

build_veyon_plugin(macos-platform
	NAME MacOsPlatform
	SOURCES
	MacOsCoreFunctions.cpp
	MacOsCoreFunctions.h
	MacOsFilesystemFunctions.cpp
	MacOsFilesystemFunctions.h
	MacOsInputDeviceFunctions.cpp
	MacOsInputDeviceFunctions.h
	MacOsKeyboardShortcutTrapper.h
	MacOsNetworkFunctions.cpp
	MacOsNetworkFunctions.h
	MacOsPlatformPlugin.cpp
	MacOsPlatformPlugin.h
	MacOsServiceFunctions.cpp
	MacOsServiceFunctions.h
	MacOsSessionFunctions.cpp
	MacOsSessionFunctions.h
	MacOsUserFunctions.cpp
	MacOsUserFunctions.h
	)
