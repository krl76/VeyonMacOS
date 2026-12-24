include(WindowsBuildHelpers)

file(GLOB veyoncore_SOURCES
	${CMAKE_CURRENT_SOURCE_DIR}/src/*.h
	${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
	${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/*.ui
	${CMAKE_CURRENT_SOURCE_DIR}/src/Configuration/*.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/Configuration/*.h
	)

if(VEYON_BUILD_APPLE)
	list(APPEND veyoncore_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/H264Codec_mac.mm)
	set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/H264Codec_mac.mm PROPERTIES
		COMPILE_OPTIONS "-fobjc-arc;-Wno-deprecated-declarations"
		SKIP_PRECOMPILE_HEADERS ON
		SKIP_UNITY_BUILD_INCLUSION ON
	)
endif()

configure_file(${CMAKE_CURRENT_SOURCE_DIR}/builddata.qrc.in ${CMAKE_CURRENT_BINARY_DIR}/builddata.qrc)
set(core_RESOURCES
	${CMAKE_CURRENT_SOURCE_DIR}/resources/core.qrc
	${CMAKE_CURRENT_BINARY_DIR}/builddata.qrc
	)

add_library(veyon-core SHARED ${veyoncore_SOURCES} ${core_RESOURCES} ${libvncclient_SOURCES})

if(VEYON_BUILD_WINDOWS)
	# includes <windows.h>, whose macros must not leak into other sources
	set_source_files_properties(src/PluginManager.cpp src/GitHubUpdater.cpp src/H264Codec_win.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION TRUE)
endif()

target_compile_definitions(veyon-core PRIVATE XK_KOREAN)

set_default_target_properties(veyon-core)

target_compile_options(veyon-core PRIVATE -Wno-parentheses)

target_include_directories(veyon-core PUBLIC
	${CMAKE_CURRENT_BINARY_DIR}
	${CMAKE_CURRENT_SOURCE_DIR}/src
	${CMAKE_CURRENT_BINARY_DIR}/src
	)

target_link_libraries(veyon-core PUBLIC
	Qt${QT_MAJOR_VERSION}::Concurrent
	Qt${QT_MAJOR_VERSION}::Gui
	Qt${QT_MAJOR_VERSION}::Network
	Qt${QT_MAJOR_VERSION}::Widgets
	qca-qt${QT_MAJOR_VERSION}
	)

if(WITH_QT6)
	# required by qca-qt6
	target_link_libraries(veyon-core PUBLIC Qt6::Core5Compat)
endif()

# dlopen()/dlsym() for the build version check of plugins (separate libdl before glibc 2.34)
target_link_libraries(veyon-core PRIVATE ${CMAKE_DL_LIBS})

if(WITH_TESTS)
	target_link_libraries(veyon-core PUBLIC Qt${QT_MAJOR_VERSION}::Test)
endif()

target_link_libraries(veyon-core PUBLIC OpenSSL::SSL)

if(VEYON_BUILD_APPLE)
	target_link_libraries(veyon-core PRIVATE
		"-framework VideoToolbox"
		"-framework CoreMedia"
		"-framework CoreVideo"
		"-framework Foundation"
	)
endif()

# for veyon-core and everything using it (separate libpthread before glibc 2.34); it no longer comes
# along with a public LibVNCClient
set(CMAKE_THREAD_PREFER_PTHREAD TRUE)
find_package(Threads REQUIRED)
target_link_libraries(veyon-core PUBLIC Threads::Threads)

if(WITH_BUNDLED_LIBVNC)
	# static bundled client: linked in, its symbols are not exported
	target_link_libraries(veyon-core PRIVATE vncclient)
	# before the include directories of Qt, QCA and OpenSSL, which may come along with other RFB headers
	target_include_directories(veyon-core BEFORE PRIVATE $<TARGET_PROPERTY:vncclient,INTERFACE_INCLUDE_DIRECTORIES>)
	# users of public headers with RFB protocol definitions (rfb/rfbproto.h, wire formats only)
	target_include_directories(veyon-core BEFORE INTERFACE $<TARGET_PROPERTY:vncclient,INTERFACE_INCLUDE_DIRECTORIES>)
	if(NOT APPLE)
		target_link_options(veyon-core PRIVATE "-Wl,--exclude-libs,$<TARGET_FILE_NAME:vncclient>")
	endif()
else()
	target_link_libraries(veyon-core PUBLIC LibVNC::LibVNCClient)
endif()

if(VEYON_BUILD_WINDOWS)
	# add Windows Socket, Shell, and MediaFoundation libraries required by libvncclient, GitHubUpdater, and H264Codec
	target_link_libraries(veyon-core PRIVATE -lws2_32 -lshell32 -lmfplat -lmfuuid -lwmcodecdspuuid -lstrmiids -lole32 -loleaut32)
	set_target_properties(veyon-core PROPERTIES PREFIX "")
	add_windows_resources(veyon-core
		NAME VeyonCore
		DESCRIPTION "Veyon Core Library")
	if(NOT WITH_CORE_ONLY)
		install(TARGETS veyon-core RUNTIME DESTINATION ${VEYON_LIB_DIR})
	endif()
else()
	if(NOT WITH_CORE_ONLY)
		install(TARGETS veyon-core LIBRARY DESTINATION ${VEYON_LIB_DIR})
	endif()
endif()

if(VEYON_BUILD_WINDOWS)
	target_compile_definitions(veyon-core PUBLIC _WIN32_WINNT=0x0602)
endif()

if(WITH_PCH)
	set(PCH ${CMAKE_CURRENT_SOURCE_DIR}/src/PrecompiledHeader.h)
	target_precompile_headers(veyon-core PRIVATE ${PCH})

	add_pch_target(veyon-application-pch ${PCH})
	if(CMAKE_COMPILE_OPTIONS_PIE)
		target_compile_options(veyon-application-pch PRIVATE ${CMAKE_COMPILE_OPTIONS_PIE})
	endif()
	if(CMAKE_LINK_OPTIONS_PIE)
		target_link_options(veyon-application-pch PRIVATE ${CMAKE_LINK_OPTIONS_PIE})
	endif()

	add_pch_target(veyon-library-pch ${PCH})
	set_target_properties(veyon-library-pch PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
endif()
