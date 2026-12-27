# SPDX-License-Identifier: Apache-2.0
# Lance le vrai Studio, puis vérifie qu'il n'a écrit aucun fichier QML compilé sur le disque.
# Qt partage ce cache entre toutes les versions installées : quand l'une le réécrit, celle qui est
# ouverte plante (voir le début de main.cpp).
set(cache_dir "${WORK_DIR}/qmlcache")
set(capture "${WORK_DIR}/capture.png")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${cache_dir}")
foreach(name QML_DISK_CACHE QML_DISABLE_DISK_CACHE QML_FORCE_DISK_CACHE)
    unset(ENV{${name}})
endforeach()
set(ENV{QML_DISK_CACHE_PATH} "${cache_dir}")
set(ENV{OPENSTITCH_USAGE_LOG} "${WORK_DIR}/usage")

execute_process(COMMAND "${STUDIO}" --software --screenshot "${capture}"
    RESULT_VARIABLE code OUTPUT_VARIABLE output ERROR_VARIABLE output TIMEOUT 100)
if(NOT code STREQUAL "0" OR NOT EXISTS "${capture}")
    message(FATAL_ERROR "Studio n'a pas fait sa capture (code ${code}) :\n${output}")
endif()
file(GLOB_RECURSE cached "${cache_dir}/*")
list(LENGTH cached count)
if(count GREATER 0)
    message(FATAL_ERROR "Studio a écrit ${count} fichiers dans le cache QML partagé")
endif()
