# SPDX-License-Identifier: Apache-2.0
# cmake -DROOT=<dépôt> -DSHARE=<vcpkg share> -DDEST=<dossier> -P deploy_licenses.cmake
file(MAKE_DIRECTORY "${DEST}")
file(COPY "${ROOT}/LICENSE" "${ROOT}/THIRD_PARTY_LICENSES.md" DESTINATION "${DEST}")
file(COPY "${ROOT}/packaging/licenses/lgpl-3.0.txt" "${ROOT}/packaging/licenses/gpl-3.0.txt"
     DESTINATION "${DEST}/qt")
if(NOT CMAKE_HOST_WIN32) # police de l'interface hors Windows (OpenStitchFonts.cmake)
    file(COPY "${ROOT}/packaging/licenses/selawik-ofl-1.1.txt" DESTINATION "${DEST}")
endif()
if(SHARE)
    file(GLOB notices "${SHARE}/*/copyright")
    foreach(notice IN LISTS notices)
        get_filename_component(dir "${notice}" DIRECTORY)
        get_filename_component(package "${dir}" NAME)
        # Outils de construction et de test : absents de l'application livrée.
        if(package MATCHES "^(vcpkg-|pkgconf$|catch2$|boost-cmake$)")
            continue()
        endif()
        configure_file("${notice}" "${DEST}/${package}.txt" COPYONLY)
    endforeach()
endif()