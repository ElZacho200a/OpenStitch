# Triplet vcpkg arm64-osx avec la version minimale de macOS du paquet Studio : sans elle, les
# dépendances viseraient la version de la machine de construction (CMAKE_OSX_DEPLOYMENT_TARGET).
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 13.3)
