add_library(getopt
	getopt.c
	getopt.h
	getopt_long.c
)
target_include_directories(getopt SYSTEM INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

