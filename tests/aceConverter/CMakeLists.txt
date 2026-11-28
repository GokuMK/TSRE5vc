qt_add_executable(tsre_ace_converter_tests
    ConverterTests.cpp
    "${PROJECT_SOURCE_DIR}/src/aceConverter/AceConverter.cpp"
    "${PROJECT_SOURCE_DIR}/src/aceConverter/AceConverterCommand.cpp"
    "${PROJECT_SOURCE_DIR}/src/aceConverter/AceConverterWindow.cpp"
    "${PROJECT_SOURCE_DIR}/src/aceConverter/KtxPack.cpp"
    "${PROJECT_SOURCE_DIR}/src/tsre/texture/KtxDocument.cpp"
    "${PROJECT_SOURCE_DIR}/src/tsre/texture/AceDocument.cpp"
    "${PROJECT_SOURCE_DIR}/src/tsre/fileFunctions/RouteFiles.cpp"
    "${PROJECT_SOURCE_DIR}/src/tsre/fileFunctions/FileBuffer.cpp"
    "${PROJECT_SOURCE_DIR}/src/tsre/fileFunctions/ReadFile.cpp"
    "${PROJECT_SOURCE_DIR}/src/tsre/texture/DxtCodec.cpp"
    "${PROJECT_SOURCE_DIR}/src/tsre/texture/DdsImage.cpp"
    "${PROJECT_SOURCE_DIR}/src/tsre/texture/DdsDocument.cpp"
)
target_include_directories(tsre_ace_converter_tests PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_BINARY_DIR}/generated")
target_link_libraries(tsre_ace_converter_tests PRIVATE Qt6::Widgets Qt6::OpenGL tsre_zstd)
add_test(NAME ace_converter COMMAND tsre_ace_converter_tests --app $<TARGET_FILE:TSRE5vc>)
set_tests_properties(ace_converter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
