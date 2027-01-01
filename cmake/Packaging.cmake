# OpenClonk, http://www.openclonk.org
#
# Copyright (c) 2009-2018, The OpenClonk Team and contributors
#
# Distributed under the terms of the ISC license; see accompanying file
# "COPYING" for details.
#
# "Clonk" is a registered trademark of Matthes Bender, used with permission.
# See accompanying file "TRADEMARK" for details.
#
# To redistribute this file separately, substitute the full license texts
# for the above references.

############################################################################
# Installation, game data packing, macOS bundle, NSIS installer, and CPack
############################################################################
if(OC_PLATFORM_WEB)
	return()
endif()

# Don't allow installation for WITH_AUTOMATIC_UPDATE because otherwise
# the installed binary wouldn't find its game data in the system data path.
if(WITH_AUTOMATIC_UPDATE)
	if(WITH_APPDIR_INSTALLATION)
		install(CODE "MESSAGE(\"WITH_APPDIR_INSTALLATION is enabled, installation will create an AppDir\")")
	else()
		install(CODE "MESSAGE(SEND_ERROR \"Installation is only supported for WITH_AUTOMATIC_UPDATE disabled\")")
	endif()
endif()

if(NOT C4GROUP_TOOL_ONLY)
	# hack to build the data on install, see
	# http://public.kitware.com/Bug/view.php?id=8438
	add_custom_target(data)
	set_property(TARGET data PROPERTY FOLDER "Setup")
	install(
		CODE
		"execute_process(
			COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target data
		)"
	)
endif()

if(NOT APPLE AND NOT C4GROUP_TOOL_ONLY)
	foreach(_icon_size 32 64 128 256 512)
		install(
			FILES ${CMAKE_CURRENT_SOURCE_DIR}/src/res/oc${_icon_size}.png
			DESTINATION share/icons/hicolor/${_icon_size}x${_icon_size}/apps
			RENAME openclonk.png
		)
	endforeach()
endif()

# Export native tools for later use in cross-compile builds
if(NOT CMAKE_CROSSCOMPILING)
	export(TARGETS c4group oc-licenses-into-code FILE ${CMAKE_BINARY_DIR}/NativeToolsExport.cmake NAMESPACE native-)
endif()

if(NOT C4GROUP_TOOL_ONLY AND (NOT APPLE OR TARGET openclonk))
	# NOTE: The scripts that do the autobuilds and ultimately the automated
	# releases as well keep their own list of group files around currently.
	# So if you change anything here, change it in the release scripts as well.
	# See openclonk-release-scripts.git/groupcontent.py
	set(OC_C4GROUPS
		Graphics.ocg
		Material.ocg
		Sound.ocg
		System.ocg
		Objects.ocd
		Decoration.ocd
		Arena.ocf
		Parkour.ocf
		Defense.ocf
		Missions.ocf
		Tutorials.ocf
		Worlds.ocf
	)
	if(APPLE)
		list(APPEND OC_C4GROUPS Music.ocg)
	endif()

	if(APPLE AND TARGET openclonk)
		# The post-build steps below pack the game data with c4group
		add_dependencies(openclonk ${native_c4group})
	endif()
	foreach(group ${OC_C4GROUPS})
		if(APPLE AND TARGET openclonk)
			if(CMAKE_GENERATOR STREQUAL Xcode)
				add_custom_command(TARGET openclonk
					POST_BUILD COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tools/osx_pack_gamedata.sh"
					"$<TARGET_FILE:${native_c4group}>"
					"${CMAKE_CURRENT_SOURCE_DIR}/planet/${group}"
					# leave out third parameter here so the script can figure out Xcode-ish paths as usual
				)
			else()
				add_custom_command(TARGET openclonk
					POST_BUILD COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tools/osx_pack_gamedata.sh"
					"$<TARGET_FILE:${native_c4group}>"
					"${CMAKE_CURRENT_SOURCE_DIR}/planet/${group}"
					"${CMAKE_CURRENT_BINARY_DIR}/openclonk.app/Contents/Resources"
				)
			endif()
		else()
			add_custom_command(
				OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${group}
				COMMAND "${native_c4group}" ARGS "${CMAKE_CURRENT_SOURCE_DIR}/planet/${group}" -tz "${CMAKE_CURRENT_BINARY_DIR}/${group}"
				MAIN_DEPENDENCY ${CMAKE_CURRENT_SOURCE_DIR}/planet/${group}
				DEPENDS "${native_c4group}"
				VERBATIM
				USES_TERMINAL # Hack: prevent parallel execution (for ninja), c4group tends to fail otherwise
			)
			install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${group} DESTINATION share/games/openclonk)
		endif()
	endforeach()
	if(APPLE)
		# Signing an executable inside an app also seals its resources. Do this
		# after packing game data, once all bundle contents are final.
		find_program(OC_CODESIGN codesign)
		if(OC_CODESIGN)
			add_custom_command(TARGET openclonk POST_BUILD
				COMMAND "${OC_CODESIGN}" --force --sign - "$<TARGET_BUNDLE_DIR:openclonk>"
				VERBATIM)
		endif()
	endif()
endif()

if(NOT APPLE)
	if(NOT HEADLESS_ONLY)
		install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/planet/Music.ocg DESTINATION share/games/openclonk)
	endif()
	if(NOT C4GROUP_TOOL_ONLY)
		# group files (game data)
		add_custom_target(groups DEPENDS ${OC_C4GROUPS})
		set_property(TARGET groups PROPERTY FOLDER "Setup")
		add_dependencies(data groups)
	endif()
	# Install binaries
	install(TARGETS c4group DESTINATION bin)
endif()

if(NOT HEADLESS_ONLY AND NOT C4GROUP_TOOL_ONLY)
	if(NOT APPLE)
		install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/openclonk.desktop DESTINATION share/applications)
		install(CODE "message(\"Note: Run update-desktop-database to install clonk:// protocol handler\")")
		install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/openclonk.appdata.xml DESTINATION share/appdata)

		if(WITH_APPDIR_INSTALLATION)
			# AppDir expects binaries in /usr/bin
			install(TARGETS openclonk DESTINATION bin)
		else()
			install(TARGETS openclonk DESTINATION games)
		endif()
	else()
		install(TARGETS openclonk BUNDLE DESTINATION .)
		install(TARGETS c4group c4script RUNTIME DESTINATION .)
	endif()
endif()

############################################################################
# setup_openclonk.exe
############################################################################
if(NOT C4GROUP_TOOL_ONLY)
	find_program(MAKENSIS makensis PATHS [HKEY_LOCAL_MACHINE\\SOFTWARE\\NSIS])

	if(NOT HEADLESS_ONLY)
		add_custom_command(
			OUTPUT setup_openclonk.exe
			COMMAND ${MAKENSIS} -NOCD -DSRCDIR=${CMAKE_CURRENT_SOURCE_DIR} -DPROGRAMFILES=$PROGRAMFILES "-DPRODUCT_NAME=${C4ENGINENAME}" "-DPRODUCT_COMPANY=${C4PROJECT}" "-DCLONK=$<TARGET_FILE_DIR:openclonk>\\$<TARGET_FILE_NAME:openclonk>" "-DC4GROUP=$<TARGET_FILE_DIR:c4group>\\$<TARGET_FILE_NAME:c4group>" ${CMAKE_CURRENT_SOURCE_DIR}/tools/install/oc.nsi "-XOutFile setup_openclonk.exe"
			MAIN_DEPENDENCY
				${CMAKE_CURRENT_SOURCE_DIR}/tools/install/oc.nsi
			DEPENDS
				${CMAKE_CURRENT_SOURCE_DIR}/tools/install/header.bmp
				${CMAKE_CURRENT_SOURCE_DIR}/tools/install/inst.ico
				${CMAKE_CURRENT_SOURCE_DIR}/tools/install/uninst.ico
				${OC_C4GROUPS} openclonk c4group
			VERBATIM
		)

		add_custom_target(setup
			DEPENDS setup_openclonk.exe groups
		)
		set_property(TARGET setup PROPERTY FOLDER "Setup")
	endif()
endif()

############################################################################
# CPack support
############################################################################
set(CPACK_PACKAGE_NAME "openclonk")
set(CPACK_PACKAGE_VENDOR "${C4PROJECT_URL}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "OpenClonk - A game mix out of tactic, strategy and Jump & Run")
set(CPACK_PACKAGE_VERSION "${C4XVER1}.${C4XVER2}")
set(CPACK_PACKAGE_VERSION_MAJOR "${C4XVER1}")
set(CPACK_PACKAGE_VERSION_MINOR "${C4XVER2}")
set(CPACK_PACKAGE_FILE_NAME "openclonk-${C4XVER1}.${C4XVER2}")
set(CPACK_SOURCE_PACKAGE_FILE_NAME "openclonk-src-${C4XVER1}.${C4XVER2}")
set(CPACK_SOURCE_GENERATOR "TGZ;ZIP")
include(CPack)
