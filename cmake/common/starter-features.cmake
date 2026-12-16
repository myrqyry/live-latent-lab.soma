# Validate versioned opt-in features before wiring targets.
string(JSON _starter_type ERROR_VARIABLE _starter_error TYPE "${buildspec}" starter)
if(_starter_error OR NOT _starter_type STREQUAL "OBJECT")
  message(FATAL_ERROR "buildspec starter must be an object")
endif()
string(JSON _starter_version_type TYPE "${buildspec}" starter schemaVersion)
string(JSON _starter_version GET "${buildspec}" starter schemaVersion)
if(NOT _starter_version_type STREQUAL "NUMBER" OR NOT _starter_version STREQUAL "1")
  message(FATAL_ERROR "Unsupported starter schemaVersion")
endif()
string(JSON _starter_features_type TYPE "${buildspec}" starter features)
if(NOT _starter_features_type STREQUAL "ARRAY")
  message(FATAL_ERROR "starter.features must be an array")
endif()
string(JSON _starter_count LENGTH "${buildspec}" starter features)
# The editor schema is the shared registry for generator and CMake.
file(READ "${CMAKE_CURRENT_LIST_DIR}/../../buildspec.schema.json" _starter_schema)
string(
  JSON
  _available
  LENGTH "${_starter_schema}"
  properties
  starter
  properties
  features
  items
  enum
)
math(EXPR _available_last "${_available} - 1")
set(_known_features "")
foreach(_index RANGE 0 ${_available_last})
  string(
    JSON
    _known
    GET "${_starter_schema}"
    properties
    starter
    properties
    features
    items
    enum
    ${_index}
  )
  if(NOT _known MATCHES "^[a-z][a-z0-9-]*$")
    message(FATAL_ERROR "Unsafe feature identifier in schema")
  endif()
  list(APPEND _known_features "${_known}")
endforeach()
set(STARTER_FEATURES "")
if(_starter_count GREATER 0)
  math(EXPR _starter_last "${_starter_count} - 1")
  foreach(_i RANGE 0 ${_starter_last})
    string(JSON _type TYPE "${buildspec}" starter features ${_i})
    string(JSON _feature GET "${buildspec}" starter features ${_i})
    if(NOT _type STREQUAL "STRING" OR NOT _feature IN_LIST _known_features)
      message(FATAL_ERROR "Unknown starter feature: ${_feature}")
    endif()
    if(_feature IN_LIST STARTER_FEATURES)
      message(FATAL_ERROR "Duplicate starter feature: ${_feature}")
    endif()
    list(APPEND STARTER_FEATURES "${_feature}")
  endforeach()
endif()
