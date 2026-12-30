if (SUQOS_DEPLOY_DIR AND EXISTS "${SUQOS_DEPLOY_DIR}")
    add_custom_command(
            TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:${PROJECT_NAME}>
            "${SUQOS_DEPLOY_DIR}/SUQOS.exe"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_PDB_FILE:${PROJECT_NAME}>
            "${SUQOS_DEPLOY_DIR}/SUQOS.pdb"
            COMMENT "DEPLOYING SUQOS.exe"
    )
endif()
