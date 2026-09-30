cmake_minimum_required(VERSION 4.2)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Use an out-of-source build")
endif()
if(NOT DEFINED VCPKG_ROOT)
  set(VCPKG_ROOT "$ENV{VCPKG_ROOT}")
endif()
set(CMAKE_TOOLCHAIN_FILE "${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "")
project(DIAMOND VERSION 0.1.0 LANGUAGES CXX)
get_filename_component(WORKSPACE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(COMMON_LIB_F4VR_PATH "${WORKSPACE_ROOT}/libraries_and_tools/CommonLibF4VR" CACHE PATH "CommonLibF4VR source")
set(RPS_SDK_ROOT "${WORKSPACE_ROOT}/my_frameworks_and_sdks/RPS_SDK" CACHE PATH "Released SDK authority")
set(ENABLE_FALLOUT_F4 OFF CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_NG OFF CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_VR ON CACHE BOOL "" FORCE)
set(F4SE_SUPPORT_XBYAK OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMON_LIB_F4VR_PATH}/CommonLibF4" "CommonLibF4" EXCLUDE_FROM_ALL)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

add_library(DiamondProfile STATIC src/Profile.cpp src/WeaponPack.cpp src/Admission.cpp src/SlideMotion.cpp src/Magazine.cpp src/PouchConfig.cpp src/ReloadSounds.cpp src/GrabLocations.cpp)
target_compile_features(DiamondProfile PUBLIC cxx_std_23)
target_include_directories(DiamondProfile PUBLIC src include "${RPS_SDK_ROOT}/SDK/ROCK/include")
target_link_libraries(DiamondProfile PRIVATE nlohmann_json::nlohmann_json)

set(IMGUI "${WORKSPACE_ROOT}/../devtools/imgui")
add_library(DiamondUI STATIC src/PouchUI.cpp src/AmmoUI.cpp "${IMGUI}/imgui.cpp" "${IMGUI}/imgui_draw.cpp" "${IMGUI}/imgui_tables.cpp" "${IMGUI}/imgui_widgets.cpp" "${IMGUI}/backends/imgui_impl_dx11.cpp")
target_compile_features(DiamondUI PUBLIC cxx_std_23)
target_include_directories(DiamondUI PUBLIC "${WORKSPACE_ROOT}/my_frameworks_and_sdks/RPS_UI_Framework/SDK/include" PRIVATE "${IMGUI}" "${IMGUI}/backends")
target_compile_definitions(DiamondUI PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(DiamondUI PRIVATE /utf-8 /MP2)
target_link_libraries(DiamondUI PUBLIC DiamondProfile PRIVATE spdlog::spdlog d3d11 d3dcompiler)

add_library(DIAMOND SHARED src/Plugin.cpp src/Runtime.cpp src/SlideDriver.cpp src/ReloadDriver.cpp src/NativeReload.cpp src/NativeSound.cpp src/NativeAmmoHUD.cpp src/NativeCasing.cpp src/AmmoPouch.cpp src/PouchHaptics.cpp src/MagazineHands.cpp src/exports.def)
target_compile_features(DIAMOND PRIVATE cxx_std_23)
target_compile_definitions(DIAMOND PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_include_directories(DIAMOND PRIVATE "${RPS_SDK_ROOT}/SDK/PAPER/include")
target_include_directories(DIAMOND PRIVATE "${WORKSPACE_ROOT}/main_projects/ROCK/third_party/openvr")
target_link_libraries(DIAMOND PRIVATE "${WORKSPACE_ROOT}/main_projects/ROCK/third_party/openvr/openvr_api.lib")
target_link_libraries(DIAMOND PRIVATE DiamondProfile DiamondUI CommonLibF4::CommonLibF4 spdlog::spdlog shell32.lib)
target_precompile_headers(DIAMOND PRIVATE src/PCH.h)
target_compile_options(DIAMOND PRIVATE /W4 /permissive- /utf-8 /Zi /EHsc /external:anglebrackets /external:W0)
target_link_options(DIAMOND PRIVATE /DEF:${CMAKE_CURRENT_SOURCE_DIR}/src/exports.def
  "$<$<CONFIG:Release>:/DEBUG:FULL;/INCREMENTAL:NO;/OPT:REF;/OPT:ICF>")

# The test build deploys DLL/PDB and the validated Glock slide variant pack.
# MO2 enablement remains a user action.
option(POST_BUILD_COPY_PLUGIN "Deploy DIAMOND DLL/PDB" OFF)
set(COPY_PLUGIN_BASE_PATH "" CACHE PATH "DIAMOND mod directory")
if(POST_BUILD_COPY_PLUGIN)
  if(COPY_PLUGIN_BASE_PATH STREQUAL "")
    message(FATAL_ERROR "Deployment requires COPY_PLUGIN_BASE_PATH")
  endif()
  add_custom_command(TARGET DIAMOND POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:DIAMOND>" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_PDB_FILE:DIAMOND>" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/package" "${COPY_PLUGIN_BASE_PATH}"
    COMMENT "Deploying DIAMOND to ${COPY_PLUGIN_BASE_PATH}")
endif()

add_executable(DiamondProfileCheck tools/ProfileCheck.cpp)
target_link_libraries(DiamondProfileCheck PRIVATE DiamondProfile)
enable_testing()
add_executable(DiamondProfileTests tests/ProfileTests.cpp)
target_link_libraries(DiamondProfileTests PRIVATE DiamondProfile nlohmann_json::nlohmann_json)
target_compile_options(DiamondProfileTests PRIVATE /UNDEBUG)
add_test(NAME DiamondProfileTests COMMAND DiamondProfileTests "${CMAKE_CURRENT_SOURCE_DIR}/data/Glock.json")

add_executable(DiamondSlideTests tests/SlideTests.cpp src/SlideDriver.cpp)
target_link_libraries(DiamondSlideTests PRIVATE DiamondProfile)
target_include_directories(DiamondSlideTests PRIVATE "${RPS_SDK_ROOT}/SDK/PAPER/include")
target_compile_options(DiamondSlideTests PRIVATE /UNDEBUG)
target_compile_definitions(DiamondSlideTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
add_test(NAME DiamondSlideTests COMMAND DiamondSlideTests "${CMAKE_CURRENT_SOURCE_DIR}/data/Glock.json")
add_executable(DiamondGrabLocationTests tests/GrabLocationsTests.cpp src/SlideDriver.cpp)
target_link_libraries(DiamondGrabLocationTests PRIVATE DiamondProfile nlohmann_json::nlohmann_json)
target_include_directories(DiamondGrabLocationTests PRIVATE "${RPS_SDK_ROOT}/SDK/PAPER/include")
target_compile_options(DiamondGrabLocationTests PRIVATE /UNDEBUG)
target_compile_definitions(DiamondGrabLocationTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
add_dependencies(DiamondSlideTests DiamondGrabLocationTests)
add_test(NAME DiamondGrabLocationTests COMMAND DiamondGrabLocationTests "${CMAKE_CURRENT_SOURCE_DIR}/data" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/operating-grab-locations.json")

add_executable(DiamondVariantTests tests/VariantTests.cpp)
target_link_libraries(DiamondVariantTests PRIVATE DiamondProfile nlohmann_json::nlohmann_json)
target_compile_options(DiamondVariantTests PRIVATE /UNDEBUG)
add_test(NAME DiamondVariantTests COMMAND DiamondVariantTests "${CMAKE_CURRENT_SOURCE_DIR}/data/Glock.json" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/glock-native-sources.json")

add_executable(DiamondMagazineTests tests/MagazineTests.cpp)
target_link_libraries(DiamondMagazineTests PRIVATE DiamondProfile nlohmann_json::nlohmann_json)
target_compile_options(DiamondMagazineTests PRIVATE /UNDEBUG)
add_test(NAME DiamondMagazineTests COMMAND DiamondMagazineTests "${CMAKE_CURRENT_SOURCE_DIR}/data/GlockMagazines.json")

add_executable(DiamondReloadTests tests/ReloadTests.cpp src/ReloadDriver.cpp src/SlideDriver.cpp)
target_link_libraries(DiamondReloadTests PRIVATE DiamondProfile spdlog::spdlog)
target_include_directories(DiamondReloadTests PRIVATE "${RPS_SDK_ROOT}/SDK/PAPER/include")
target_compile_definitions(DiamondReloadTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(DiamondReloadTests PRIVATE DIAMOND_GRAB_POINTS_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/operating-grab-locations.json")
target_compile_options(DiamondReloadTests PRIVATE /UNDEBUG)
add_test(NAME DiamondReloadTests COMMAND DiamondReloadTests "${CMAKE_CURRENT_SOURCE_DIR}/data/Glock.json" "${CMAKE_CURRENT_SOURCE_DIR}/data/GlockMagazines.json")
add_test(NAME DiamondDrumReloadTests COMMAND DiamondReloadTests "${CMAKE_CURRENT_SOURCE_DIR}/data/Glock.json" "${CMAKE_CURRENT_SOURCE_DIR}/data/GlockMagazines.json" 0x2e6c)
add_test(NAME DiamondReloadSoundTests COMMAND DiamondReloadTests "${CMAKE_CURRENT_SOURCE_DIR}/data/Glock.json" "${CMAKE_CURRENT_SOURCE_DIR}/data/GlockMagazines.json" 0xfa4 "${CMAKE_CURRENT_SOURCE_DIR}/data/GlockSounds.json")
add_executable(DiamondSoundTests tests/SoundTests.cpp)
target_link_libraries(DiamondSoundTests PRIVATE DiamondProfile)
target_compile_options(DiamondSoundTests PRIVATE /UNDEBUG)
add_test(NAME DiamondSoundTests COMMAND DiamondSoundTests "${CMAKE_CURRENT_SOURCE_DIR}/data")
add_dependencies(DiamondReloadTests DiamondSoundTests)

add_executable(DiamondPouchTests tests/PouchTests.cpp)
target_link_libraries(DiamondPouchTests PRIVATE DiamondProfile)
target_include_directories(DiamondPouchTests PRIVATE "${WORKSPACE_ROOT}/my_frameworks_and_sdks/RPS_UI_Framework/SDK/include")
target_compile_options(DiamondPouchTests PRIVATE /UNDEBUG)
add_test(NAME DiamondPouchTests COMMAND DiamondPouchTests "${CMAKE_CURRENT_BINARY_DIR}/test-output/pouch/DIAMOND.ini")
add_executable(DiamondPouchUITests tests/PouchUITests.cpp)
target_link_libraries(DiamondPouchUITests PRIVATE DiamondUI d3d11)
target_compile_definitions(DiamondPouchUITests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(DiamondPouchUITests PRIVATE /UNDEBUG)
add_test(NAME DiamondPouchUITests COMMAND DiamondPouchUITests "${CMAKE_CURRENT_BINARY_DIR}/test-output/pouch/ready.bmp")
add_executable(DiamondWeaponHUDTests tests/WeaponHUDTests.cpp)
target_link_libraries(DiamondWeaponHUDTests PRIVATE DiamondUI)
target_compile_options(DiamondWeaponHUDTests PRIVATE /UNDEBUG)
add_test(NAME DiamondWeaponHUDTests COMMAND DiamondWeaponHUDTests)
add_executable(DiamondAmmoUITests tests/AmmoUITests.cpp)
target_link_libraries(DiamondAmmoUITests PRIVATE DiamondUI d3d11)
target_compile_definitions(DiamondAmmoUITests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(DiamondAmmoUITests PRIVATE /UNDEBUG)
add_test(NAME DiamondAmmoUITests COMMAND DiamondAmmoUITests "${CMAKE_CURRENT_BINARY_DIR}/test-output/ammo")
add_executable(DiamondMagazineHandsTests tests/MagazineHandsTests.cpp src/MagazineHands.cpp)
target_link_libraries(DiamondMagazineHandsTests PRIVATE DiamondProfile)
target_compile_options(DiamondMagazineHandsTests PRIVATE /UNDEBUG)
add_test(NAME DiamondMagazineHandsTests COMMAND DiamondMagazineHandsTests "${CMAKE_CURRENT_SOURCE_DIR}/data/GlockMagazines.json")
add_dependencies(DiamondReloadTests DiamondPouchTests DiamondPouchUITests DiamondWeaponHUDTests DiamondAmmoUITests DiamondMagazineHandsTests)

if(POST_BUILD_COPY_PLUGIN)
  add_custom_target(DiamondTestProfile
    COMMAND $<TARGET_FILE:DiamondProfileCheck> "${CMAKE_CURRENT_SOURCE_DIR}/data/Glock.json"
    COMMAND $<TARGET_FILE:DiamondProfileCheck> --grab-locations "${CMAKE_CURRENT_SOURCE_DIR}/data/GrabLocations.json" "${CMAKE_CURRENT_SOURCE_DIR}/data"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/Glock.json" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND/Glock.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/GlockMagazines.json" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND/GlockMagazines.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/GlockSounds.json" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND/GlockSounds.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/GrabLocations.json" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND/GrabLocations.json"
    COMMAND ${CMAKE_COMMAND} -E rm -f "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND/AmmoPouch.json"
    DEPENDS DIAMOND DiamondProfileCheck
    COMMENT "Validating and deploying authored reload profiles")
  foreach(weapon IN ITEMS RU556 M1A Timberwolf)
    add_custom_command(TARGET DiamondTestProfile POST_BUILD
      COMMAND $<TARGET_FILE:DiamondProfileCheck> "${CMAKE_CURRENT_SOURCE_DIR}/data/${weapon}.json"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/${weapon}.json" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND/${weapon}.json"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/${weapon}Magazines.json" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND/${weapon}Magazines.json"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/${weapon}Sounds.json" "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins/DIAMOND/${weapon}Sounds.json")
  endforeach()
endif()

foreach(weapon IN ITEMS RU556 M1A Timberwolf)
  add_test(NAME Diamond${weapon}Profiles COMMAND DiamondProfileCheck "${CMAKE_CURRENT_SOURCE_DIR}/data/${weapon}.json")
  add_test(NAME Diamond${weapon}Hands COMMAND DiamondMagazineHandsTests "${CMAKE_CURRENT_SOURCE_DIR}/data/${weapon}Magazines.json")
endforeach()
foreach(magazine IN ITEMS 0x4cb9 0x89ee 0x1ed3 0x89eb 0x267e 0x89e8 0x2684 0x89e3)
  add_test(NAME DiamondRU556Reload_${magazine} COMMAND DiamondReloadTests "${CMAKE_CURRENT_SOURCE_DIR}/data/RU556.json" "${CMAKE_CURRENT_SOURCE_DIR}/data/RU556Magazines.json" ${magazine} "${CMAKE_CURRENT_SOURCE_DIR}/data/RU556Sounds.json")
endforeach()
foreach(magazine IN ITEMS 0x106f 0x1070 0x26b9 0x26ba)
  add_test(NAME DiamondM1AReload_${magazine} COMMAND DiamondReloadTests "${CMAKE_CURRENT_SOURCE_DIR}/data/M1A.json" "${CMAKE_CURRENT_SOURCE_DIR}/data/M1AMagazines.json" ${magazine} "${CMAKE_CURRENT_SOURCE_DIR}/data/M1ASounds.json")
endforeach()
foreach(magazine IN ITEMS 0x2071 0x2072)
  add_test(NAME DiamondTimberwolfReload_${magazine} COMMAND DiamondReloadTests "${CMAKE_CURRENT_SOURCE_DIR}/data/Timberwolf.json" "${CMAKE_CURRENT_SOURCE_DIR}/data/TimberwolfMagazines.json" ${magazine} "${CMAKE_CURRENT_SOURCE_DIR}/data/TimberwolfSounds.json")
endforeach()
