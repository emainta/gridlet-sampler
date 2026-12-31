# Post-build helper to copy built VST3/CLAP bundles into a `develop` folder
# for quick testing in a DAW.
#
# Expected variables via -D:
#   FORMAT      = "vst3" or "clap"
#   SOURCE_PATH = path to built GridletSampler.vst3 (dir) or GridletSampler.clap (file)

if(NOT DEFINED FORMAT OR NOT DEFINED SOURCE_PATH)
  message(FATAL_ERROR "install_dev.cmake requires -DFORMAT=... and -DSOURCE_PATH=...")
endif()

if(NOT EXISTS "${SOURCE_PATH}")
  message(WARNING "[install_dev] Source artifact does not exist: ${SOURCE_PATH}")
  return()
endif()

get_filename_component(_name "${SOURCE_PATH}" NAME)

if(WIN32)
  if(FORMAT STREQUAL "vst3")
    set(_candidates "C:/Program Files/Common Files/VST3/develop")
    if(DEFINED ENV{LOCALAPPDATA})
      list(APPEND _candidates "$ENV{LOCALAPPDATA}/Programs/Common/VST3/develop")
    endif()
  elseif(FORMAT STREQUAL "clap")
    set(_candidates "C:/Program Files/Common Files/CLAP/develop")
    if(DEFINED ENV{LOCALAPPDATA})
      list(APPEND _candidates "$ENV{LOCALAPPDATA}/Programs/Common/CLAP/develop")
    endif()
  endif()
elseif(APPLE)
  if(FORMAT STREQUAL "vst3")
    set(_candidates "$ENV{HOME}/Library/Audio/Plug-Ins/VST3/develop")
  elseif(FORMAT STREQUAL "clap")
    set(_candidates "$ENV{HOME}/Library/Audio/Plug-Ins/CLAP/develop")
  endif()
else()
  if(FORMAT STREQUAL "vst3")
    set(_candidates "$ENV{HOME}/.vst3/develop")
  elseif(FORMAT STREQUAL "clap")
    set(_candidates "$ENV{HOME}/.clap/develop")
  endif()
endif()

set(_installed FALSE)
foreach(_dir IN LISTS _candidates)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_dir}"
    RESULT_VARIABLE _mkdir_res
    OUTPUT_QUIET ERROR_QUIET
  )
  if(_mkdir_res EQUAL 0 AND EXISTS "${_dir}")
    set(_dest "${_dir}/${_name}")
    if(IS_DIRECTORY "${SOURCE_PATH}")
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -E remove_directory "${_dest}"
        OUTPUT_QUIET ERROR_QUIET
      )
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${SOURCE_PATH}" "${_dest}"
        RESULT_VARIABLE _copy_res
        OUTPUT_QUIET ERROR_QUIET
      )
    else()
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -E copy "${SOURCE_PATH}" "${_dest}"
        RESULT_VARIABLE _copy_res
        OUTPUT_QUIET ERROR_QUIET
      )
    endif()
    if(_copy_res EQUAL 0 AND EXISTS "${_dest}")
      message(STATUS "[install_dev] Copied ${FORMAT} -> ${_dest}")
      set(_installed TRUE)
      break()
    endif()
  endif()
endforeach()

if(NOT _installed)
  message(WARNING "[install_dev] Could not write ${FORMAT} (${_name}) to any candidate folder: ${_candidates}")
endif()
