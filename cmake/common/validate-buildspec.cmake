# Validate the build manifest before it becomes CMake, package or resource input.
# Also usable with cmake -DBUILDSPEC_FILE=... -P scripts/validate-buildspec.cmake.
function(starter_json_string out)
  string(JSON _type ERROR_VARIABLE _error TYPE "${buildspec}" ${ARGN})
  if(_error OR NOT _type STREQUAL "STRING")
    message(FATAL_ERROR "buildspec: expected string at ${ARGN}")
  endif()
  string(JSON _value GET "${buildspec}" ${ARGN})
  string(STRIP "${_value}" _trimmed)
  string(LENGTH "${_value}" _length)
  if(_length EQUAL 0 OR _length GREATER 1024 OR NOT _trimmed STREQUAL _value)
    message(FATAL_ERROR "buildspec: empty, oversized or untrimmed value at ${ARGN}")
  endif()
  foreach(_code RANGE 1 31)
    string(ASCII ${_code} _control)
    string(FIND "${_value}" "${_control}" _found)
    if(NOT _found EQUAL -1)
      message(FATAL_ERROR "buildspec: control character at ${ARGN}")
    endif()
  endforeach()
  string(ASCII 127 _control)
  string(FIND "${_value}" "${_control}" _found)
  if(NOT _found EQUAL -1)
    message(FATAL_ERROR "buildspec: control character at ${ARGN}")
  endif()
  foreach(
    _code
    IN
    ITEMS 34 59 92 36 96
  )
    string(ASCII ${_code} _unsafe)
    string(FIND "${_value}" "${_unsafe}" _found)
    if(NOT _found EQUAL -1)
      message(FATAL_ERROR "buildspec: unsafe metadata at ${ARGN}")
    endif()
  endforeach()
  set(${out} "${_value}" PARENT_SCOPE)
endfunction()

function(starter_hash)
  starter_json_string(_hash ${ARGN})
  string(LENGTH "${_hash}" _length)
  if(NOT _length EQUAL 64 OR NOT _hash MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "buildspec: expected lowercase SHA-256 at ${ARGN}")
  endif()
endfunction()

function(starter_validate_buildspec)
  string(JSON _type ERROR_VARIABLE _error TYPE "${buildspec}")
  if(_error OR NOT _type STREQUAL "OBJECT")
    message(FATAL_ERROR "buildspec: expected JSON object")
  endif()
  # CMake strings cannot faithfully represent a NUL. Refuse JSON-escaped NUL
  # before extracting strings, including in nested data.
  if(buildspec MATCHES "\\\\u0000")
    message(FATAL_ERROR "buildspec: NUL escape is not supported")
  endif()
  starter_json_string(_module name)
  string(LENGTH "${_module}" _length)
  string(TOLOWER "${_module}" _lower)
  if(
    _length GREATER 80
    OR NOT _module MATCHES "^[A-Za-z0-9][A-Za-z0-9_-]*$"
    OR
      _lower
        MATCHES
        "^(con|prn|aux|nul|com[0-9]|lpt[0-9]|all|all_build|zero_check|run_tests|clean|help|install|test|package|package_source|edit_cache|rebuild_cache|plugin-support|soma-[a-z0-9-]+-test)$"
  )
    message(FATAL_ERROR "buildspec: invalid or reserved module name")
  endif()
  foreach(
    _field
    IN
    ITEMS displayName description author email website version
  )
    starter_json_string(_${_field} ${_field})
  endforeach()
  if(NOT _email MATCHES "^[^@ ]+@[^@ ]+\\.[^@ ]+$")
    message(FATAL_ERROR "buildspec: invalid email")
  endif()
  if(NOT _website MATCHES "^https?://[^/@ ]+(/[^ ]*)?$")
    message(FATAL_ERROR "buildspec: website must be an HTTP(S) URL without credentials or spaces")
  endif()
  if(NOT _version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "buildspec: version must contain three numeric components")
  endif()
  string(REPLACE "." ";" _parts "${_version}")
  foreach(_part IN LISTS _parts)
    string(LENGTH "${_part}" _length)
    if(_length GREATER 5 OR _part MATCHES "^0[0-9]" OR _part GREATER 65535)
      message(FATAL_ERROR "buildspec: version components must be canonical integers from 0 to 65535")
    endif()
  endforeach()
  starter_json_string(_bundle platformConfig macos bundleId)
  if(NOT _bundle MATCHES "^[A-Za-z0-9]+[A-Za-z0-9-]*(\\.[A-Za-z0-9]+[A-Za-z0-9-]*)+$" OR _bundle MATCHES "-(\\.|$)")
    message(FATAL_ERROR "buildspec: invalid reverse-DNS bundle identifier")
  endif()
  foreach(_dep IN ITEMS obs-studio prebuilt qt6)
    foreach(_field IN ITEMS version baseUrl label)
      starter_json_string(_dep_${_field} dependencies ${_dep} ${_field})
    endforeach()
    if(NOT _dep_version MATCHES "^[A-Za-z0-9][A-Za-z0-9._-]*$" OR _dep_version MATCHES "\\.\\.")
      message(FATAL_ERROR "buildspec: invalid dependency version for ${_dep}")
    endif()
    if(NOT _dep_baseUrl MATCHES "^https://[^/@ ]+(/[^ ]*)?$")
      message(FATAL_ERROR "buildspec: dependency baseUrl must be HTTPS for ${_dep}")
    endif()
    foreach(_map IN ITEMS revision debugSymbols)
      string(JSON _map_type ERROR_VARIABLE _missing TYPE "${buildspec}" dependencies ${_dep} ${_map})
      if(NOT _missing AND NOT _map_type STREQUAL "OBJECT")
        message(FATAL_ERROR "buildspec: expected object for ${_dep}/${_map}")
      endif()
    endforeach()
    foreach(_platform IN ITEMS macos windows-x64)
      starter_hash(dependencies ${_dep} hashes ${_platform})
      string(JSON _revision_type ERROR_VARIABLE _missing TYPE "${buildspec}" dependencies ${_dep} revision ${_platform})
      if(NOT _missing)
        string(JSON _revision GET "${buildspec}" dependencies ${_dep} revision ${_platform})
        if(NOT _revision_type MATCHES "^(NUMBER|STRING)$" OR NOT _revision MATCHES "^[0-9]+$")
          message(FATAL_ERROR "buildspec: invalid dependency revision for ${_dep}/${_platform}")
        endif()
      endif()
      string(
        JSON
        _debug_type
        ERROR_VARIABLE _missing
        TYPE "${buildspec}"
        dependencies
        ${_dep}
        debugSymbols
        ${_platform}
      )
      if(NOT _missing)
        starter_hash(dependencies ${_dep} debugSymbols ${_platform})
      endif()
    endforeach()
  endforeach()
endfunction()
