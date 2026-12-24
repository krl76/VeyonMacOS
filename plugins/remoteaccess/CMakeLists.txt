include(BuildVeyonPlugin)

build_veyon_plugin(remoteaccess
	NAME RemoteAccess
	SOURCES
	RemoteAccessFeaturePlugin.h
	RemoteAccessFeaturePlugin.cpp
	RemoteAccessWidget.h
	RemoteAccessWidget.cpp
	remoteaccess.qrc)

if(VEYON_BUILD_WINDOWS)
	set_source_files_properties(RemoteAccessFeaturePlugin.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION TRUE)
	target_link_libraries(remoteaccess PRIVATE -lgdi32 -luser32)
endif()
