file(MAKE_DIRECTORY "${OUT}")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/locales" "${CMAKE_CURRENT_LIST_DIR}/translations"
     "${CMAKE_CURRENT_LIST_DIR}/CREDITS.md" "${LOCAL}/original.iso" DESTINATION "${OUT}")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/docs/guide" DESTINATION "${OUT}/docs")
file(COPY "${LOCAL}/generated" DESTINATION "${OUT}" FILES_MATCHING
     PATTERN "*.exe" PATTERN "disc.json" PATTERN "disc.iso")
