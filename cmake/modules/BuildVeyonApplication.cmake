# BuildVeyonApplication.cmake - Copyright (c) 2019-2026 Tobias Junghans
#
# description: build Veyon application
# usage: build_veyon_application(<NAME> <SOURCES>)
include (WindowsBuildHelpers)

function(build_veyon_application TARGET)
	cmake_parse_arguments(PARSE_ARGV 1 arg
		""
		""
		"SOURCES")

	if(VEYON_BUILD_ANDROID)
		add_library(${TARGET} SHARED ${arg_SOURCES})
	else()
		add_executable(${TARGET} ${arg_SOURCES})
		install(TARGETS ${TARGET} RUNTIME DESTINATION bin)
	endif()
	target_include_directories(${TARGET} PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/src)
	if(CMAKE_COMPILE_OPTIONS_PIE)
		target_compile_options(${TARGET} PRIVATE ${CMAKE_COMPILE_OPTIONS_PIE})
	endif()
	if(CMAKE_LINK_OPTIONS_PIE)
		target_link_options(${TARGET} PRIVATE ${CMAKE_LINK_OPTIONS_PIE})
	endif()
	target_link_libraries(${TARGET} PRIVATE veyon-core)
	set_default_target_properties(${TARGET})
	if(WITH_PCH)
		target_precompile_headers(${TARGET} REUSE_FROM veyon-application-pch)
	endif()
	if (VEYON_BUILD_WINDOWS)
		add_windows_resources(${TARGET} ${ARGN})
	endif()
endfunction()
