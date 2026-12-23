# Collect the complete transitive runtime dependency closure for the staged
# Windows executables and DLLs. This runs in CMake script mode after the
# manually selected Veyon and Qt files have been staged.
if(POLICY CMP0207)
  cmake_policy(SET CMP0207 NEW)
endif()
if(NOT DEFINED VEYON_STAGE_DIR OR NOT DEFINED VEYON_MINGW_BIN_DIR)
  message(FATAL_ERROR "VEYON_STAGE_DIR and VEYON_MINGW_BIN_DIR are required")
endif()

file(REAL_PATH "${VEYON_STAGE_DIR}" _stage_real)
file(REAL_PATH "${VEYON_MINGW_BIN_DIR}" _mingw_bin_real)

file(GLOB_RECURSE _executables LIST_DIRECTORIES FALSE "${_stage_real}/*.exe")
file(GLOB_RECURSE _libraries LIST_DIRECTORIES FALSE "${_stage_real}/*.dll")

if(NOT _executables)
  message(FATAL_ERROR "No Windows executables found in ${_stage_real}")
endif()

file(GET_RUNTIME_DEPENDENCIES
  EXECUTABLES ${_executables}
  LIBRARIES ${_libraries}
  DIRECTORIES "${_mingw_bin_real}" "${_stage_real}"
  # Exclude Windows API-set imports before resolution. Optional Windows
  # feature DLLs are filtered from the unresolved list below because CMake's
  # pre-exclusion matching differs across Windows/CMake versions.
  PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
  RESOLVED_DEPENDENCIES_VAR _resolved_dependencies
  UNRESOLVED_DEPENDENCIES_VAR _unresolved_dependencies
  CONFLICTING_DEPENDENCIES_PREFIX _conflicting_dependencies
)

# Copy every resolved MinGW/UCRT64 runtime DLL that is not already staged.
# Windows system DLLs are deliberately left to the operating system.
string(TOLOWER "${_mingw_bin_real}/" _mingw_bin_prefix_lower)
foreach(_dependency IN LISTS _resolved_dependencies)
  file(REAL_PATH "${_dependency}" _dependency_real)
  string(TOLOWER "${_dependency_real}" _dependency_lower)
  string(FIND "${_dependency_lower}" "${_mingw_bin_prefix_lower}" _prefix_position)
  if(_prefix_position EQUAL 0)
    get_filename_component(_dependency_name "${_dependency_real}" NAME)
    if(NOT EXISTS "${_stage_real}/${_dependency_name}")
      message(STATUS "Bundling runtime dependency: ${_dependency_name}")
      file(COPY_FILE "${_dependency_real}" "${_stage_real}/${_dependency_name}")
    endif()
  endif()
endforeach()

# The stage directory intentionally contains the selected Qt and OpenSSL
# DLL versions. CMake reports same-name copies in the MinGW directory as
# conflicts; keep the staged copies and report the condition without failing.
if(_conflicting_dependencies_FILENAMES)
  message(WARNING "Multiple candidate DLLs found; staged copies take precedence: ${_conflicting_dependencies_FILENAMES}")
endif()

# These optional Windows components can be imported by system libraries on
# some runner images. They are part of Windows, not the Veyon redistributable.
set(_optional_windows_feature_dlls
  azureattestmanager.dll
  azureattestnormal.dll
  hvsifiletrust.dll
  pdmutilities.dll
  wtdsensor.dll
  wpaxholder.dll
  wtdccm.dll
)
set(_remaining_unresolved_dependencies)
foreach(_dependency IN LISTS _unresolved_dependencies)
  get_filename_component(_dependency_name "${_dependency}" NAME)
  string(TOLOWER "${_dependency_name}" _dependency_name_lower)
  if(_dependency_name_lower IN_LIST _optional_windows_feature_dlls)
    message(STATUS "Ignoring optional Windows feature DLL: ${_dependency_name}")
  else()
    list(APPEND _remaining_unresolved_dependencies "${_dependency}")
  endif()
endforeach()

if(_remaining_unresolved_dependencies)
  message(STATUS "Unresolved Windows runtime dependencies:")
  foreach(_dependency IN LISTS _remaining_unresolved_dependencies)
    message(STATUS "  ${_dependency}")
  endforeach()
  message(FATAL_ERROR "Windows runtime dependency scan found unresolved application DLLs")
endif()
