# SPDX-License-Identifier: Apache-2.0
# Ce qu'il faut à côté d'un exécutable pour qu'il démarre et soit redistribuable sur un PC vierge.

# Runtime Visual C++ (vcruntime140, msvcp140...) copié à côté de l'exécutable : windeployqt ne le
# fournit pas, et un Windows neuf ne l'a pas. Microsoft autorise ce déploiement local.
if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE) # inclus dans Windows 10 et 11
    include(InstallRequiredSystemLibraries)
    set(OPENSTITCH_MSVC_RUNTIME ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS})
    if(NOT OPENSTITCH_MSVC_RUNTIME)
        message(WARNING "Runtime Visual C++ introuvable : les binaires exigeront le Redistributable.")
    endif()
endif()

function(openstitch_deploy_msvc_runtime target)
    if(MSVC AND OPENSTITCH_MSVC_RUNTIME)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${OPENSTITCH_MSVC_RUNTIME}
                "$<TARGET_FILE_DIR:${target}>"
            COMMENT "Copie du runtime Visual C++ à côté de ${target}")
    endif()
endfunction()

# Licences du projet et des bibliothèques livrées, dans <exe>/licenses.
function(openstitch_deploy_licenses target)
    set(share "")
    if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
        set(share "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} "-DROOT=${PROJECT_SOURCE_DIR}" "-DSHARE=${share}"
            "-DDEST=$<TARGET_FILE_DIR:${target}>/licenses"
            -P "${PROJECT_SOURCE_DIR}/cmake/deploy_licenses.cmake"
        COMMENT "Copie des licences à côté de ${target}")
endfunction()