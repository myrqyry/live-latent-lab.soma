# Common build dependencies module

include_guard(GLOBAL)

# Verify the compressed bytes on every use, including existing caches.
# Never overwrite a pre-existing corrupt archive or delete an unowned tree.
function(starter_verified_archive path url expected)
  if(IS_SYMLINK "${path}" OR IS_DIRECTORY "${path}")
    message(FATAL_ERROR "Dependency archive is not a regular file: ${path}")
  endif()
  if(NOT EXISTS "${path}")
    string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef nonce)
    set(temp "${path}.download-${nonce}")
    message(STATUS "Downloading ${url}")
    file(DOWNLOAD "${url}" "${temp}" STATUS download_status TLS_VERIFY ON TIMEOUT 900 INACTIVITY_TIMEOUT 60)
    list(GET download_status 0 code)
    if(NOT code EQUAL 0)
      file(REMOVE "${temp}")
      message(FATAL_ERROR "Dependency download failed: ${download_status}")
    endif()
    file(SHA256 "${temp}" observed)
    if(NOT observed STREQUAL expected)
      file(REMOVE "${temp}")
      message(FATAL_ERROR "Dependency SHA-256 mismatch: ${url}")
    endif()
    file(RENAME "${temp}" "${path}" NO_REPLACE RESULT published)
    if(NOT published STREQUAL "0")
      file(REMOVE "${temp}")
      message(FATAL_ERROR "Cannot publish dependency archive: ${published}")
    endif()
  endif()
  file(SHA256 "${path}" observed)
  if(NOT observed STREQUAL expected)
    message(FATAL_ERROR "Dependency SHA-256 mismatch: ${path}; move the suspect archive aside before retrying")
  endif()
endfunction()

# Local dependency storage is a trusted, single-writer workspace. A receipt
# binds extraction to a verified archive; it does not authenticate every
# extracted file or mutable build product. Do not adopt an existing unowned
# tree, nor overwrite a developer's modified OBS checkout on pin changes.
function(starter_check_dependency_tree owned dependency version)
  if(dependency STREQUAL "prebuilt" OR dependency STREQUAL "qt6")
    if(NOT EXISTS "${owned}/share/obs-deps/VERSION")
      message(FATAL_ERROR "Dependency version marker missing: ${owned}")
    endif()
    file(READ "${owned}/share/obs-deps/VERSION" actual_version)
    string(STRIP "${actual_version}" actual_version)
    if(NOT actual_version STREQUAL version)
      message(FATAL_ERROR "Dependency version differs from pin: ${owned}")
    endif()
    if(dependency STREQUAL "qt6" AND NOT EXISTS "${owned}/lib/cmake/Qt6/Qt6Config.cmake")
      message(FATAL_ERROR "Qt6 package config missing: ${owned}")
    endif()
  elseif(dependency STREQUAL "obs-studio" AND NOT EXISTS "${owned}/CMakeLists.txt")
    message(FATAL_ERROR "OBS source tree missing CMakeLists.txt: ${owned}")
  endif()
endfunction()

function(
  starter_extract_dependency
  archive
  destination
  marker
  expected
  dependency
  version
)
  if(IS_SYMLINK "${destination}" OR IS_SYMLINK "${marker}" OR IS_DIRECTORY "${marker}")
    message(FATAL_ERROR "Unexpected dependency destination or receipt link")
  endif()
  if(EXISTS "${destination}")
    if(NOT IS_DIRECTORY "${destination}" OR NOT EXISTS "${marker}")
      message(FATAL_ERROR "Unowned dependency destination: ${destination}; move it aside before retrying")
    endif()
    file(READ "${marker}" receipt)
    if(NOT receipt STREQUAL expected)
      message(
        FATAL_ERROR
        "Dependency receipt differs from pin: ${destination}; preserve or move the old tree before retrying"
      )
    endif()
    starter_check_dependency_tree("${destination}" "${dependency}" "${version}")
    return()
  endif()
  string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef nonce)
  set(stage "${destination}.extract-${nonce}")
  file(MAKE_DIRECTORY "${stage}")
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${stage}")
  if(dependency STREQUAL "obs-studio")
    cmake_path(GET destination FILENAME name)
    set(extracted "${stage}/${name}")
  else()
    set(extracted "${stage}")
  endif()
  if(NOT IS_DIRECTORY "${extracted}" OR IS_SYMLINK "${extracted}")
    message(FATAL_ERROR "Pinned archive has unexpected extraction layout: ${stage}")
  endif()
  starter_check_dependency_tree("${extracted}" "${dependency}" "${version}")
  # CMake NO_REPLACE uses a file-link operation on some hosts and cannot
  # publish directories. The resolver holds its cooperative workspace lock.
  if(EXISTS "${destination}" OR IS_SYMLINK "${destination}")
    message(FATAL_ERROR "Dependency destination appeared during extraction: ${destination}")
  endif()
  file(RENAME "${extracted}" "${destination}" RESULT published)
  if(NOT published STREQUAL "0")
    message(FATAL_ERROR "Cannot publish extracted dependency: ${published}")
  endif()
  if(dependency STREQUAL "obs-studio")
    file(REMOVE_RECURSE "${stage}")
  endif()
  file(WRITE "${marker}.new-${nonce}" "${expected}")
  file(RENAME "${marker}.new-${nonce}" "${marker}")
endfunction()

# _setup_obs_studio: Create obs-studio build project, then build libobs and obs-frontend-api
function(_setup_obs_studio)
  if(NOT libobs_DIR)
    set(_is_fresh --fresh)
  endif()

  if(OS_WINDOWS)
    set(_cmake_generator "${CMAKE_GENERATOR}")
    set(_cmake_arch -A "${arch},version=${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}")
    set(_cmake_extra "-DCMAKE_SYSTEM_VERSION=${CMAKE_SYSTEM_VERSION}" -DENABLE_SCRIPTING=OFF)
  elseif(OS_MACOS)
    set(_cmake_generator "Xcode")
    set(_cmake_arch "-DCMAKE_OSX_ARCHITECTURES:STRING=arm64\;x86_64")
    set(_cmake_extra "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
  endif()

  message(STATUS "Configure ${label} (${arch})")
  execute_process(
    COMMAND
      "${CMAKE_COMMAND}" -S "${dependencies_dir}/${_obs_destination}" -B
      "${dependencies_dir}/${_obs_destination}/build_${arch}" -G "${_cmake_generator}" ${_cmake_arch}
      -DOBS_CMAKE_VERSION:STRING=3.0.0 -DENABLE_PLUGINS:BOOL=OFF -DENABLE_FRONTEND:BOOL=OFF
      -DOBS_VERSION_OVERRIDE:STRING=${_obs_version} "-DCMAKE_PREFIX_PATH=${CMAKE_PREFIX_PATH}" ${_is_fresh}
      ${_cmake_extra}
    RESULT_VARIABLE _process_result
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_QUIET
  )
  message(STATUS "Configure ${label} (${arch}) - done")

  message(STATUS "Build ${label} (Debug - ${arch})")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" --build build_${arch} --target obs-frontend-api --config Debug --parallel
    WORKING_DIRECTORY "${dependencies_dir}/${_obs_destination}"
    RESULT_VARIABLE _process_result
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_QUIET
  )
  message(STATUS "Build ${label} (Debug - ${arch}) - done")

  message(STATUS "Build ${label} (Release - ${arch})")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" --build build_${arch} --target obs-frontend-api --config Release --parallel
    WORKING_DIRECTORY "${dependencies_dir}/${_obs_destination}"
    RESULT_VARIABLE _process_result
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_QUIET
  )
  message(STATUS "Build ${label} (Reelase - ${arch}) - done")

  message(STATUS "Install ${label} (${arch})")
  execute_process(
    COMMAND
      "${CMAKE_COMMAND}" --install build_${arch} --component Development --config Debug --prefix "${dependencies_dir}"
    WORKING_DIRECTORY "${dependencies_dir}/${_obs_destination}"
    RESULT_VARIABLE _process_result
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_QUIET
  )
  execute_process(
    COMMAND
      "${CMAKE_COMMAND}" --install build_${arch} --component Development --config Release --prefix "${dependencies_dir}"
    WORKING_DIRECTORY "${dependencies_dir}/${_obs_destination}"
    RESULT_VARIABLE _process_result
    COMMAND_ERROR_IS_FATAL ANY
    OUTPUT_QUIET
  )
  message(STATUS "Install ${label} (${arch}) - done")
endfunction()

# _check_dependencies: Fetch and extract pre-built OBS build dependencies
function(_check_dependencies)
  file(MAKE_DIRECTORY "${dependencies_dir}")
  file(LOCK "${dependencies_dir}/.starter-dependencies.lock" GUARD FUNCTION TIMEOUT 120)
  file(READ "${CMAKE_CURRENT_SOURCE_DIR}/buildspec.json" buildspec)

  string(JSON dependency_data GET "${buildspec}" dependencies)

  foreach(dependency IN LISTS dependencies_list)
    string(JSON data GET "${dependency_data}" ${dependency})
    string(JSON version GET "${data}" version)
    string(JSON hash GET "${data}" hashes ${platform})
    string(JSON url GET "${data}" baseUrl)
    string(JSON label GET "${data}" label)
    string(JSON revision ERROR_VARIABLE error GET "${data}" revision ${platform})

    message(STATUS "Setting up ${label} (${arch})")

    set(file "${${dependency}_filename}")
    set(destination "${${dependency}_destination}")
    string(REPLACE "VERSION" "${version}" file "${file}")
    string(REPLACE "VERSION" "${version}" destination "${destination}")
    string(REPLACE "ARCH" "${arch}" file "${file}")
    string(REPLACE "ARCH" "${arch}" destination "${destination}")
    if(revision)
      string(REPLACE "_REVISION" "_v${revision}" file "${file}")
      string(REPLACE "-REVISION" "-v${revision}" file "${file}")
    else()
      string(REPLACE "_REVISION" "" file "${file}")
      string(REPLACE "-REVISION" "" file "${file}")
    endif()

    if(dependency STREQUAL obs-studio)
      set(url "${url}/${file}")
    else()
      set(url "${url}/${version}/${file}")
    endif()
    set(archive "${dependencies_dir}/${file}")
    set(owned "${dependencies_dir}/${destination}")
    set(marker "${dependencies_dir}/.dependency_${dependency}_${arch}.sha256")
    starter_verified_archive("${archive}" "${url}" "${hash}")
    starter_extract_dependency("${archive}" "${owned}" "${marker}" "${hash}" "${dependency}" "${version}")
    if(dependency STREQUAL prebuilt)
      list(PREPEND CMAKE_PREFIX_PATH "${dependencies_dir}/${destination}")
    elseif(dependency STREQUAL qt6)
      list(PREPEND CMAKE_PREFIX_PATH "${dependencies_dir}/${destination}")
    elseif(dependency STREQUAL obs-studio)
      set(_obs_version ${version})
      set(_obs_destination "${destination}")
      list(PREPEND CMAKE_PREFIX_PATH "${dependencies_dir}")
    endif()

    message(STATUS "Setting up ${label} (${arch}) - done")
  endforeach()

  list(REMOVE_DUPLICATES CMAKE_PREFIX_PATH)

  set(CMAKE_PREFIX_PATH ${CMAKE_PREFIX_PATH} CACHE PATH "CMake prefix search path" FORCE)

  _setup_obs_studio()
endfunction()
