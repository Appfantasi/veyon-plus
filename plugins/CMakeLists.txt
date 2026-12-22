file(GLOB plugins RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/*)

foreach(plugin ${plugins})
	if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/${plugin})
		if(NOT plugin STREQUAL "filetransfer" OR WITH_FILETRANSFER)
			add_subdirectory(${plugin})
		endif()
	endif()
endforeach()
