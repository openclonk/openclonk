# Emscripten-only ports. The main build imports native executable tools.
add_library(openclonk-web-dependencies INTERFACE)
set(oc_web_ports -sUSE_ZLIB=1 -sUSE_LIBPNG=1 -sUSE_LIBJPEG=1 -sUSE_FREETYPE=1 -sUSE_SDL=2)
if(Audio_TK STREQUAL "SDL_Mixer")
	list(APPEND oc_web_ports "--use-port=sdl2_mixer:formats=ogg")
endif()
target_compile_options(openclonk-web-dependencies INTERFACE ${oc_web_ports} -fexceptions)
target_link_options(openclonk-web-dependencies INTERFACE ${oc_web_ports} -fexceptions)

function(oc_configure_web_client target)
	set(web_dir "${CMAKE_CURRENT_BINARY_DIR}/web")
	set_target_properties(${target} PROPERTIES SUFFIX ".mjs" RUNTIME_OUTPUT_DIRECTORY "${web_dir}")
	target_link_libraries(${target} PRIVATE openclonk-web-dependencies)
	target_link_options(${target} PRIVATE
		-sMIN_WEBGL_VERSION=2
		-sMAX_WEBGL_VERSION=2
		-sMODULARIZE=1
		-sEXPORT_ES6=1
		-sENVIRONMENT=web
		-sALLOW_MEMORY_GROWTH=1
		-sINITIAL_MEMORY=134217728
		-sMAXIMUM_MEMORY=1073741824
		-sSTACK_SIZE=4194304
		-sFORCE_FILESYSTEM=1
		-sEXPORTED_RUNTIME_METHODS=FS,IDBFS,callMain
		-lidbfs.js
		$<$<CONFIG:Debug>:-sASSERTIONS=2>
	)

	# The target executable is Wasm, while packaging must run on the build host.
	find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
	option(OC_WEB_INCLUDE_MUSIC "Package optional music for the Web client" ON)
	set(planet_dir "${CMAKE_CURRENT_SOURCE_DIR}/planet")
	set(shell_dir "${CMAKE_CURRENT_SOURCE_DIR}/tools/web")
	set(OC_WEB_SCENARIOS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../openclonk_scenarios"
	    CACHE PATH "OpenClonk scenarios checkout for browser Slime World assets")
	if(NOT EXISTS "${OC_WEB_SCENARIOS_DIR}/SlimeWorld.ocs/Scenario.txt")
		message(FATAL_ERROR "Set OC_WEB_SCENARIOS_DIR to the openclonk_scenarios checkout.")
	endif()
	set(game_groups System.ocg Graphics.ocg Material.ocg Objects.ocd Decoration.ocd Sound.ocg
	                Experimental.ocf Tutorials.ocf)
	set(pack_options)
	if(OC_WEB_INCLUDE_MUSIC)
		list(APPEND game_groups Music.ocg)
		list(APPEND pack_options --include-music)
	endif()
	set(pack_inputs)
	foreach(group IN LISTS game_groups)
		file(GLOB_RECURSE group_files LIST_DIRECTORIES false CONFIGURE_DEPENDS "${planet_dir}/${group}/*")
		list(APPEND pack_inputs ${group_files})
	endforeach()
	file(GLOB_RECURSE slime_files LIST_DIRECTORIES false CONFIGURE_DEPENDS
		"${OC_WEB_SCENARIOS_DIR}/SlimeWorld.ocs/*")
	list(APPEND pack_inputs ${slime_files})
	set(shell_files index.html style.css shell.mjs assets.mjs profiles.mjs storage.mjs)
	list(TRANSFORM shell_files PREPEND "${shell_dir}/")
	add_custom_command(
		OUTPUT "${web_dir}/asset-manifest.json"
		COMMAND "${Python3_EXECUTABLE}" "${shell_dir}/pack_assets.py"
		        --planet "${planet_dir}" --c4group "$<TARGET_FILE:${native_c4group}>"
		        --scenarios "${OC_WEB_SCENARIOS_DIR}"
		        --output "${web_dir}" ${pack_options}
		DEPENDS ${native_c4group} "${shell_dir}/pack_assets.py" ${shell_files} ${pack_inputs}
		COMMENT "Packing and checking Web release assets"
		VERBATIM
	)
	add_custom_target(web-assets ALL DEPENDS "${web_dir}/asset-manifest.json")
	add_dependencies(web-assets ${target})

	# Exercise the experimental adapter separately from the shipped game.
	add_executable(web-transport-smoke EXCLUDE_FROM_ALL
		src/network/C4NetIOWeb.cpp
		tools/web-relay/test/web_relay_adapter_smoke.cpp
	)
	set_target_properties(web-transport-smoke PROPERTIES
		SUFFIX ".mjs" OUTPUT_NAME transport RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/web-transport-test")
	target_compile_definitions(web-transport-smoke PRIVATE COMPILED_AS_C4LIBRARY OC_WEB_PRIVATE_ROOMS)
	target_link_libraries(web-transport-smoke PRIVATE libmisc openclonk-web-dependencies)
	target_link_options(web-transport-smoke PRIVATE
		--no-entry -lwebsocket.js -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web -sEXPORTED_RUNTIME_METHODS=ccall)
endfunction()
