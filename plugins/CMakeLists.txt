option(WITH_LDAP "Build the LDAP network-object directory plugin" ON)

file(GLOB plugins RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/*)

foreach(plugin ${plugins})
	if(plugin STREQUAL "ldap" AND NOT WITH_LDAP)
		message(STATUS "Skipping optional LDAP plugin (WITH_LDAP=OFF)")
		continue()
	endif()

	if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/${plugin})
		add_subdirectory(${plugin})
	endif()
endforeach()
