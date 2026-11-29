include(BuildVeyonPlugin)

set(DEMO_EXTRA_SOURCES)
if(VEYON_BUILD_APPLE)
	list(APPEND DEMO_EXTRA_SOURCES
		MacOsDemoSourceDialog.cpp
		MacOsDemoSourceDialog.h
		MacOsScreenCaptureVncServer.mm
		MacOsScreenCaptureVncServer.h
	)
endif()

build_veyon_plugin(demo
	NAME Demo
	SOURCES
	DemoFeaturePlugin.cpp
	DemoConfigurationPage.cpp
	DemoConfigurationPage.ui
	DemoServer.cpp
	DemoServerConnection.cpp
	DemoServerProtocol.cpp
	DemoClient.cpp
	DemoFeaturePlugin.h
	DemoConfiguration.h
	DemoConfigurationPage.h
	DemoServer.h
	DemoServerConnection.h
	DemoServerProtocol.h
	DemoClient.h
	${DEMO_EXTRA_SOURCES}
	demo.qrc
	)

if(VEYON_BUILD_APPLE)
	set_source_files_properties(MacOsScreenCaptureVncServer.mm PROPERTIES
		COMPILE_OPTIONS "-fobjc-arc;-Wno-deprecated-declarations"
		SKIP_PRECOMPILE_HEADERS ON
		SKIP_UNITY_BUILD_INCLUSION ON
	)

	if(WITH_BUNDLED_LIBVNC)
		target_link_libraries(demo PRIVATE vncserver)
	else()
		target_link_libraries(demo PRIVATE LibVNC::LibVNCServer)
	endif()

	target_link_libraries(demo PRIVATE
		"-framework ScreenCaptureKit"
		"-framework CoreMedia"
		"-framework CoreVideo"
		"-framework CoreGraphics"
		"-framework AppKit"
		"-framework Foundation"
	)
endif()
