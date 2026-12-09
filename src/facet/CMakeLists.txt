#****************************************************************************
#* svcheck_facet -- the core facets (svcheck-methodology-api §3, §5;
#* svcheck-plan P2.7a): the svcheck::facet layer generated from ast/*.yaml
#* (scripts/gen_sem_model.py, with the model as a reference set), the
#* interfaces a methodology module is written against, and the registry.
#*
#* No slang here: a module sees the model and the facets only.
#****************************************************************************
set(_facet_dir "${CMAKE_CURRENT_BINARY_DIR}/gen")
file(GLOB _facet_yaml CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ast/*.yaml"
  "${CMAKE_SOURCE_DIR}/src/ast/*.yaml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${_facet_yaml} "${CMAKE_SOURCE_DIR}/scripts/gen_sem_model.py")

execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/gen_sem_model.py"
          -namespace svcheck::facet -name facet
          -refdir "sem=${CMAKE_SOURCE_DIR}/src/ast"
          "${CMAKE_CURRENT_SOURCE_DIR}/ast" "${_facet_dir}" "${PACKAGES_DIR}"
  RESULT_VARIABLE _facet_rc)
if (NOT _facet_rc EQUAL 0)
  message(FATAL_ERROR "svcheck: generating the core facets failed (scripts/gen_sem_model.py)")
endif()

file(GLOB _facet_src "${_facet_dir}/*.cpp" "${_facet_dir}/reflect/*.cpp")
add_library(svcheck_facet STATIC ${_facet_src} Registry.cpp Layer.cpp ModelIndex.cpp FacetBuilder.cpp
  Recognisers.cpp Extract.cpp)
# The generated headers name the model's as "sem/IClass.h".
get_target_property(_sem_inc svcheck_sem INTERFACE_INCLUDE_DIRECTORIES)
target_include_directories(svcheck_facet
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" "${_facet_dir}/include"
         "${_sem_inc}/svcheck"
  PRIVATE "${_facet_dir}")
target_link_libraries(svcheck_facet PUBLIC svcheck_sem)
set_target_properties(svcheck_facet PROPERTIES POSITION_INDEPENDENT_CODE ON)
