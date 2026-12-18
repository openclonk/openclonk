# OpenClonk, http://www.openclonk.org
#
# Copyright (c) 2013-2015, The OpenClonk Team and contributors
#
# Distributed under the terms of the ISC license; see accompanying file
# "COPYING" for details.
#
# "Clonk" is a registered trademark of Matthes Bender, used with permission.
# See accompanying file "TRADEMARK" for details.
#
# To redistribute this file separately, substitute the full license texts
# for the above references.

# IPO archives may contain compiler IR instead of a native symbol table.
if(NOT ENABLE_LTO)
	find_package(Python3 3.8 QUIET COMPONENTS Interpreter)
	if(MSVC)
		set(symbol_reader --msvc "${CMAKE_LINKER}")
	elseif(CMAKE_NM)
		set(symbol_reader "${CMAKE_NM}")
	endif()
	if(Python3_Interpreter_FOUND AND symbol_reader)
		add_test(NAME library_dependencies
			COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_library_dependencies.py"
				${symbol_reader} $<TARGET_FILE:libmisc> $<TARGET_FILE:libc4script> $<TARGET_FILE:libopenclonk>)
	endif()
endif()

# used by c4script and by the unit tests
set(C4SCRIPT_SOURCES
	../include/c4script/c4script.h
	../src/C4Include.cpp
	../src/script/C4ScriptStandalone.cpp
    ../src/script/C4ScriptStandaloneStubs.cpp
)

# GoogleTest is downloaded at configure time, so the tests build the same way
# on every platform without a system package. Set OC_FETCH_GTEST=OFF to use
# an installed GoogleTest instead.
option(OC_FETCH_GTEST "Download GoogleTest for the unit tests" ON)
if(OC_FETCH_GTEST)
	include(FetchContent)
	FetchContent_Declare(googletest
		URL https://github.com/google/googletest/releases/download/v1.18.0/googletest-1.18.0.tar.gz
		URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
		DOWNLOAD_EXTRACT_TIMESTAMP ON
	)
	# Link the C runtime the same way as the rest of the project on MSVC
	set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
	set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
	FetchContent_MakeAvailable(googletest)
	foreach(_target gtest gtest_main gmock gmock_main)
		set_property(TARGET ${_target} PROPERTY FOLDER "Third-party libraries")
		# Built only when a test needs them
		set_property(TARGET ${_target} PROPERTY EXCLUDE_FROM_ALL ON)
	endforeach()
	set(GTEST_FOUND 1)
	set(GMOCK_FOUND 1)
else()
	find_package(GTest CONFIG)
	if(GTest_FOUND)
		add_library(gtest ALIAS GTest::gtest)
		add_library(gmock ALIAS GTest::gmock)
		set(GTEST_FOUND 1)
		set(GMOCK_FOUND 1)
	endif()
endif()

function(create_test testName)
    set(oneValueArgs "")
    set(multiValueArgs SOURCES LIBRARIES)
    CMAKE_PARSE_ARGUMENTS(CT "" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
    add_executable("${testName}" EXCLUDE_FROM_ALL
		${CT_SOURCES}
		TestLog.cpp
		TestLog.h
		main.cpp
	)
	target_include_directories("${testName}" PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
	set_property(TARGET "${testName}" PROPERTY FOLDER "Testing")
	target_link_libraries("${testName}" PRIVATE openclonk-common gtest gmock ${CT_LIBRARIES})
	add_test(NAME "${testName}" COMMAND "${testName}")
endfunction()

if (GTEST_FOUND AND GMOCK_FOUND)

    create_test(StdMeshMath
        SOURCES
        "../src/lib/StdMeshMath.cpp"
        "../src/lib/StdMeshMath.h"
        "math/PlanetGeometryTest.cpp"
        "math/StdMeshVectorTest.cpp"
        "math/StdMeshQuaternionTest.cpp"
        )

    if(NOT HEADLESS_ONLY AND NOT C4GROUP_TOOL_ONLY AND NOT OC_PLATFORM_WEB AND HARFBUZZ_FOUND)
        create_test(TextShapingTest
            SOURCES
            "graphics/TextShapingTest.cpp"
            "../src/graphics/C4TextShaping.h"
            LIBRARIES
            libmisc
            ${HARFBUZZ_LIBRARIES}
            )
        target_compile_definitions(TextShapingTest PRIVATE
            OC_TEST_FONT_PATH="${CMAKE_SOURCE_DIR}/planet/Graphics.ocg/Endeavour.ttf"
            )
    endif()

    set(TESTS_SOURCES
        Blake2Test.cpp
        C4ControlPreSendTest.cpp
        C4GroupStringTest.cpp
        C4InputValidationTest.cpp
        C4NetIOTest.cpp
        C4RandomTest.cpp
        C4SimulationTest.cpp
        C4ObjectHandleTest.cpp
        ../src/landscape/C4ScenarioValue.cpp
        ../src/landscape/C4WeatherSimulation.cpp
        C4StringTableTest.cpp
        C4ValueTest.cpp
        C4ZipArchiveTest.cpp
        DirectExecTest.cpp
        StdFileTest.cpp
        StdStringTest.cpp
        StdUniquePtrAdaptTest.cpp
        StringSerializationTest.cpp
        TestLog.cpp
        TestLog.h
        UnicodeHandlingTest.cpp
        main.cpp
    )
    add_executable(tests EXCLUDE_FROM_ALL ${TESTS_SOURCES} ${C4SCRIPT_SOURCES})
    set_property(TARGET "tests" PROPERTY FOLDER "Testing")
    target_link_libraries(tests PRIVATE openclonk-common gtest gmock libc4script)
    if(UNIX AND NOT APPLE)
	    target_link_libraries(tests PRIVATE rt)
    endif()
    if(WIN32)
        target_link_libraries(tests PRIVATE winmm)
    endif()
    add_test(NAME tests COMMAND tests)

    # Use the console engine's real symbols instead of the standalone script stubs.
    add_executable(simulation_step_test EXCLUDE_FROM_ALL C4SimulationStepTest.cpp main.cpp)
    target_link_libraries(simulation_step_test PRIVATE openclonk-server-objects gtest)
    set_property(TARGET simulation_step_test PROPERTY FOLDER "Testing")
    add_executable(simulation_sdk_test EXCLUDE_FROM_ALL SimulationSDKTest.cpp main.cpp)
    target_link_libraries(simulation_sdk_test PRIVATE openclonk-simulation gtest)
    # Reproducible builds can remap __FILE__ to a relative path.
    foreach(target simulation_step_test simulation_sdk_test)
        target_compile_definitions(${target} PRIVATE OC_TEST_PLANET="${PROJECT_SOURCE_DIR}/planet")
    endforeach()
    add_test(NAME simulation_sdk COMMAND simulation_sdk_test --gtest_fail_fast)
    add_custom_target(simulation-tests)
    add_dependencies(simulation-tests simulation_step_test simulation-example simulation_sdk_test)
    add_dependencies(tests simulation-tests)
    add_test(NAME simulation_example COMMAND simulation-example "${PROJECT_SOURCE_DIR}/planet")
    add_test(NAME simulation_step COMMAND simulation_step_test)
    find_package(Python3 3.8 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_dependencies(simulation-tests simulation-worker openclonk-server)
        add_test(NAME simulation_python COMMAND "${Python3_EXECUTABLE}"
            "${PROJECT_SOURCE_DIR}/tools/simulation/test_simulation.py" "$<TARGET_FILE_DIR:simulation-worker>")
        add_test(NAME simulation_gameplay COMMAND "${Python3_EXECUTABLE}"
            "${PROJECT_SOURCE_DIR}/tools/simulation/test_gameplay.py" "$<TARGET_FILE_DIR:openclonk-server>")
        add_test(NAME simulation_combat_example COMMAND "${Python3_EXECUTABLE}"
            "${PROJECT_SOURCE_DIR}/tools/simulation/test_combat.py" "$<TARGET_FILE_DIR:openclonk-server>")
        set_tests_properties(simulation_python simulation_gameplay simulation_combat_example
            PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    endif()

    create_test(aul_test
        SOURCES
            aul/AulTest.cpp
			aul/AulTest.h
			aul/AulMathTest.cpp
			aul/AulPredefinedFunctionTest.cpp
			aul/AulDeathTest.cpp
			aul/AulDiagnosticsTest.cpp
			aul/AulSyntaxTest.cpp
			aul/AulSyntaxTestDetail.h
			aul/ErrorHandler.h
            ../src/script/C4ScriptStandaloneStubs.cpp
            ../src/script/C4ScriptStandalone.cpp
        LIBRARIES
            libc4script)
else()
	message(STATUS "Could NOT find GoogleTest; unit tests are disabled")
endif()

# Does not require GTest/GMock; exercises the public standalone CLI.
add_test(NAME c4script_check_exit
    COMMAND ${CMAKE_COMMAND} -DC4SCRIPT=$<TARGET_FILE:c4script>
        -P ${CMAKE_CURRENT_LIST_DIR}/C4ScriptCheck.cmake)
