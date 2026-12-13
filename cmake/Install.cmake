# Portable package: header-only core and compiled setup codec. Optional
# native backends and applications remain source-build targets.
if(GRAFITE_INSTALL)
    # Keep the exported package relocatable, and keep staged installation
    # inside its chosen prefix even when install directory overrides exist.
    foreach(_dir CMAKE_INSTALL_INCLUDEDIR CMAKE_INSTALL_LIBDIR
                 CMAKE_INSTALL_DATADIR)
        if(IS_ABSOLUTE "${${_dir}}" OR "${${_dir}}" MATCHES "(^|/)\\.\\.(/|$)")
            message(FATAL_ERROR "${_dir} must be relative to the install prefix")
        endif()
    endforeach()
    include(CMakePackageConfigHelpers)
    set(_grafite_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/grafite")
    if(TARGET grafite_core)
        install(TARGETS grafite_core grafite_session EXPORT grafiteTargets
            ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
        install(DIRECTORY include/grafite DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
            FILES_MATCHING PATTERN "*.hpp"
            PATTERN "client" EXCLUDE
            PATTERN "alsa" EXCLUDE
            PATTERN "coreaudio" EXCLUDE
            PATTERN "coremidi" EXCLUDE
            PATTERN "coreaudio_input_backend.hpp" EXCLUDE
            PATTERN "coreaudio_output_backend.hpp" EXCLUDE)
    endif()
    if(TARGET grafite_client)
        install(TARGETS grafite_client EXPORT grafiteTargets
            ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
        install(DIRECTORY include/grafite/client
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/grafite"
            FILES_MATCHING PATTERN "*.hpp")
    endif()
    # Pure Python runtime installation is independent of pip/build tooling.
    if(TARGET grafite_client)
        install(DIRECTORY python/grafite_client
            DESTINATION "${CMAKE_INSTALL_DATADIR}/grafite/python"
            FILES_MATCHING PATTERN "*.py" PATTERN "__pycache__" EXCLUDE)
    endif()
    install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/grafite")
    install(EXPORT grafiteTargets NAMESPACE grafite::
        DESTINATION "${_grafite_package_dir}")
    configure_package_config_file(cmake/grafiteConfig.cmake.in
        "${CMAKE_CURRENT_BINARY_DIR}/grafiteConfig.cmake"
        INSTALL_DESTINATION "${_grafite_package_dir}")
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/grafiteConfigVersion.cmake"
        VERSION "${PROJECT_VERSION}"
        COMPATIBILITY ExactVersion)
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/grafiteConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/grafiteConfigVersion.cmake"
        DESTINATION "${_grafite_package_dir}")
endif()

