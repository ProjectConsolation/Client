add_custom_target(
  update_build_number
  COMMAND ${CMAKE_COMMAND} -DSRC_DIR=${SRC_DIR} -DGIT_DIR=${CMAKE_SOURCE_DIR} -P ${SCRIPTS_DIR}/extern/write_build_number.cmake
  COMMENT "Checking build number..."
)
