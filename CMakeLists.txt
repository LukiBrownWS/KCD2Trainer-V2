cmake_minimum_required(VERSION 3.20)
# ASM (Stage 2B): src/engine/tick_trampoline.S, the CharacterManager::Update detour trampoline -
# same GAS/Intel-syntax technique as KCD2Trainer-SP's src/engine/tick_trampoline.S.
project(KCD2TrainerV2 VERSION 0.1.0 LANGUAGES CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(KT_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

if(WIN32)
  add_compile_definitions(KT_VERSION="${PROJECT_VERSION}" KT_VERSION_W=L"${PROJECT_VERSION}")
  # Statically link the MinGW runtime (libgcc, libstdc++, libwinpthread) into every binary that
  # ships to a machine without this toolchain installed. Without this, KCD2Trainer-V2.exe and
  # KCD2TrainerV2.dll depend on libgcc_s_seh-1.dll/libstdc++-6.dll/libwinpthread-1.dll, which exist
  # only inside MSYS2/MinGW and are absent on a stock Windows install ("... libgcc_s_seh-1.dll was
  # not found"). Confirmed by objdump -p on both binaries before this fix.
  set(KT_V2_WIN_LINK -static -static-libgcc -static-libstdc++ -Wl,--gc-sections -s)
endif()

# ---------------- layers A-E (docs/ARCHITECTURE.md; includes checked by scripts/check_layers.sh) ----------
# One static library per layer; each links only the layers below it, so A and B cannot pull in the Lua
# provider, the network or the companion. scripts/check_targets.sh checks this link list.

# A. Native Core: application logic, feature registry, configuration, contracts, item catalogue types.
add_library(kt_core STATIC
  src/core/log.cpp src/core/paths.cpp src/core/kv_config.cpp src/core/json.cpp
  src/config/settings.cpp src/config/options.cpp src/config/store_flush.cpp
  src/features/registry.cpp
  src/contracts/availability.cpp src/contracts/game_actions.cpp src/contracts/companion_config.cpp src/contracts/item_grant.cpp
  src/contracts/companion_link.cpp src/contracts/companion_diagnosis.cpp src/contracts/companion_backoff.cpp
  src/catalog/item_xml.cpp src/catalog/item_model.cpp src/catalog/item_database.cpp src/catalog/item_search.cpp
  src/catalog/item_details.cpp src/catalog/item_templates.cpp src/catalog/item_catalog.cpp)
target_include_directories(kt_core PUBLIC src)

# B. Native UI, portable part: view models without ImGui (unit tested). The ImGui/D3D12 part is
# kt_v2_render below.
add_library(kt_ui_model STATIC
  src/render/input_toggle.cpp src/render/mp_panel_model.cpp src/render/esp_view.cpp src/render/hotkeys.cpp
  src/render/item_browser_model.cpp src/render/item_grant_form.cpp src/render/inventory_view.cpp
  src/render/menu_model.cpp src/render/diagnostics_model.cpp)
target_link_libraries(kt_ui_model PUBLIC kt_core)

# C. Game Data Providers: native engine access (PE/AOB/RTTI/gEnv, tick hook) and the game's files.
set(KT_PROVIDER_SOURCES
  src/engine/pe_image.cpp src/engine/pattern.cpp src/engine/rtti.cpp src/engine/genv.cpp
  src/pak/zip_archive.cpp src/pak/inflate_stb.cpp
  src/items/item_repository.cpp src/items/item_icons.cpp src/items/item_sources.cpp)
if(WIN32)
  list(APPEND KT_PROVIDER_SOURCES src/engine/memory_win.cpp src/engine/tick_hook.cpp src/engine/tick_trampoline.S)
endif()
add_library(kt_providers STATIC ${KT_PROVIDER_SOURCES})
target_link_libraries(kt_providers PUBLIC kt_core)
# stb_image.h (MIT / public domain, third_party/stb): only its zlib decoder, for .pak entries.
target_include_directories(kt_providers PRIVATE ${KT_ROOT}/third_party/stb)
if(WIN32)
  # psapi (GameEngine::attach()'s GetModuleInformation): a stock Windows system DLL, same standing
  # as d3d12/dxgi/dwmapi below - not a MinGW runtime dependency, so check_distribution.sh's denylist
  # does not flag it.
  target_link_libraries(kt_providers PUBLIC psapi)
endif()

# D. Lua Integration (optional provider): the script channel and everything that runs client Lua.
set(KT_LUA_SOURCES
  src/engine/player_state.cpp src/engine/player_state_poll.cpp src/engine/sp_item_grant.cpp
  src/engine/player_features.cpp src/engine/buffs.cpp src/engine/esp_scan.cpp src/engine/sp_game_actions.cpp)
if(WIN32)
  list(APPEND KT_LUA_SOURCES src/engine/game_engine.cpp)
endif()
add_library(kt_lua STATIC ${KT_LUA_SOURCES})
target_link_libraries(kt_lua PUBLIC kt_providers kt_core)

# E. Multiplayer Integration: KCD:MP session, documented http_status, the optional companion.
set(KT_MP_SOURCES
  src/data/link_code.cpp src/data/link_store.cpp src/data/mp_session.cpp src/data/mp_status.cpp src/data/mp_poller.cpp
  src/data/mp_inventory.cpp src/data/mp_item_grant.cpp)
if(WIN32)
  list(APPEND KT_MP_SOURCES src/net/winhttp_client.cpp)
endif()
add_library(kt_mp STATIC ${KT_MP_SOURCES})
target_link_libraries(kt_mp PUBLIC kt_core)
if(WIN32)
  # winhttp (WinHttpClient, the multiplayer layer's transport) and bcrypt (BCryptGenRandom for the
  # kt_vitals link code) are stock Windows system DLLs as well.
  target_link_libraries(kt_mp PUBLIC winhttp bcrypt)
endif()

# Z. Composition helpers shared by the DLL, the loader and the tests.
set(KT_APP_SOURCES src/dll/attach_summary.cpp src/injector/install_check.cpp)
if(WIN32)
  list(APPEND KT_APP_SOURCES src/loader/loader_paths.cpp)
endif()
add_library(kt_app STATIC ${KT_APP_SOURCES})
target_link_libraries(kt_app PUBLIC kt_lua kt_mp kt_providers kt_ui_model kt_core)

# Everything the native tests and the tools link against.
add_library(kt_v2_portable INTERFACE)
target_link_libraries(kt_v2_portable INTERFACE kt_app kt_lua kt_mp kt_providers kt_ui_model kt_core)

# ---------------- ImGui 1.91.9 (vendored, Stage 2A renderer) ----------------
# Defined before kt_v2_render (below) so that target can link it directly, instead of relying on a
# forward reference to a target CMake has not parsed yet.
if(WIN32)
  set(KT_V2_IMGUI_DIR ${KT_ROOT}/third_party/imgui)
  add_library(kt_v2_imgui STATIC
    ${KT_V2_IMGUI_DIR}/imgui.cpp ${KT_V2_IMGUI_DIR}/imgui_draw.cpp
    ${KT_V2_IMGUI_DIR}/imgui_tables.cpp ${KT_V2_IMGUI_DIR}/imgui_widgets.cpp
    ${KT_V2_IMGUI_DIR}/backends/imgui_impl_win32.cpp ${KT_V2_IMGUI_DIR}/backends/imgui_impl_dx12.cpp)
  target_include_directories(kt_v2_imgui PUBLIC ${KT_V2_IMGUI_DIR} ${KT_V2_IMGUI_DIR}/backends)
  target_compile_definitions(kt_v2_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
  target_link_options(kt_v2_imgui PRIVATE ${KT_V2_WIN_LINK})
  # dwmapi.dll (imgui_impl_win32.cpp's DWM blur/colorization calls) and d3dcompiler_47.dll
  # (imgui_impl_dx12.cpp's D3DCompile of its embedded HLSL shaders at first use) are both stock
  # Windows system components - not a MinGW runtime DLL and not something the trainer ships -
  # confirmed present at C:\Windows\System32 on a current Windows 10/11 box, same standing as
  # d3d12.dll/dxgi.dll. check_distribution.sh only screens for MinGW-runtime DLLs, so this does not
  # change what it checks; noted here since the plan text named only d3d12/dxgi explicitly.
  target_link_libraries(kt_v2_imgui PUBLIC dwmapi d3dcompiler)
endif()

# ---------------- D3D12/DXGI vtable hook + Dx12Renderer (Stage 2A renderer core) ----------------
if(WIN32)
  set(KT_V2_RENDER_SOURCES src/render/dx12_hook.cpp src/render/dx12_renderer.cpp src/render/win32_input.cpp
    src/render/liveness_diagnostic.cpp src/render/proof_of_life.cpp src/render/player_state_panel.cpp
    src/render/mp_panel.cpp src/render/item_browser_panel.cpp src/render/player_features_panel.cpp
    src/render/world_panel.cpp src/render/main_window.cpp src/render/ui_widgets.cpp src/render/overlay.cpp
    src/render/draw_guard.cpp src/render/ui_font.cpp)
  add_library(kt_v2_render STATIC ${KT_V2_RENDER_SOURCES})
  target_include_directories(kt_v2_render PUBLIC src)
  target_compile_definitions(kt_v2_render PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  # dxguid provides the IID_* GUID storage (IID_ID3D12Device, IID_IDXGIFactory4, ...) that
  # DEFINE_GUID only declares extern on this (non-MSVC) toolchain - needed in addition to the
  # brief's own d3d12/dxgi for dx12_hook.cpp to link. kt_core (layer A) provides kt::log, used for
  # this module's own chain-safety/rollback diagnostics instead of stderr (invisible once this
  # code is running inside the injected game process). kt_v2_imgui is pulled in here (not by
  # dx12_hook.cpp, which is pure Win32/D3D12/DXGI) because Dx12Renderer (Task 3) is the first thing
  # in this target that actually drives ImGui_ImplDX12_*/ImGui_ImplWin32_*/ImGui::*.
  target_link_libraries(kt_v2_render PUBLIC d3d12 dxgi dxguid kt_ui_model kt_core kt_v2_imgui)
  target_link_options(kt_v2_render PRIVATE ${KT_V2_WIN_LINK})
endif()

# ---------------- native unit tests ----------------
file(GLOB KT_V2_NATIVE_TESTS tests/native/test_*.cpp)
add_executable(kt_v2_native_tests tests/native/main.cpp ${KT_V2_NATIVE_TESTS})
target_link_libraries(kt_v2_native_tests PRIVATE kt_v2_portable)
target_include_directories(kt_v2_native_tests PRIVATE tests/native)
target_compile_definitions(kt_v2_native_tests PRIVATE KT_SOURCE_DIR="${KT_ROOT}")
if(WIN32)
  target_compile_definitions(kt_v2_native_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  # ws2_32: test_winhttp_client.cpp's loopback socket server (tests only, not shipped).
  target_link_libraries(kt_v2_native_tests PRIVATE shell32 ole32 kt_v2_render ws2_32)
endif()

# ---------------- loader executable ----------------
if(WIN32)
  add_executable(KCD2TrainerV2Loader WIN32 src/loader/main.cpp src/injector/injector.cpp)
  set_target_properties(KCD2TrainerV2Loader PROPERTIES OUTPUT_NAME "KCD2Trainer-V2")
  target_include_directories(KCD2TrainerV2Loader PRIVATE src)
  target_compile_definitions(KCD2TrainerV2Loader PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_options(KCD2TrainerV2Loader PRIVATE -municode ${KT_V2_WIN_LINK})
  target_link_libraries(KCD2TrainerV2Loader PRIVATE kt_v2_portable shell32 ole32 advapi32 user32)
endif()

# ---------------- standalone Item Giver (console, no DLL injection) ----------------
if(WIN32)
  add_executable(KCD2TrainerV2ItemGiver src/tools/item_giver_main.cpp)
  set_target_properties(KCD2TrainerV2ItemGiver PROPERTIES OUTPUT_NAME "KCD2Trainer-V2-ItemGiver")
  target_include_directories(KCD2TrainerV2ItemGiver PRIVATE src)
  target_compile_definitions(KCD2TrainerV2ItemGiver PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_options(KCD2TrainerV2ItemGiver PRIVATE ${KT_V2_WIN_LINK})
  target_link_libraries(KCD2TrainerV2ItemGiver PRIVATE kt_v2_portable shell32 ole32)
endif()

# ---------------- trainer DLL ----------------
if(WIN32)
  add_library(KCD2TrainerV2 SHARED src/dll/entry.cpp src/dll/trainer_entry.cpp)
  set_target_properties(KCD2TrainerV2 PROPERTIES PREFIX "" OUTPUT_NAME "KCD2Trainer-V2")
  target_include_directories(KCD2TrainerV2 PRIVATE src)
  target_compile_definitions(KCD2TrainerV2 PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_options(KCD2TrainerV2 PRIVATE ${KT_V2_WIN_LINK})
  # kt_v2_render (Task 7): trainer_entry.cpp now constructs a real Dx12Renderer and calls
  # kt::render::start_liveness_diagnostic(), replacing Stage 1's NullRenderer.
  target_link_libraries(KCD2TrainerV2 PRIVATE kt_v2_portable kt_v2_render shell32 ole32)
endif()

# ---------------- DLL smoke test fixtures (scripts/dll_smoke.sh; never shipped) ----------------
if(WIN32)
  add_executable(trainer_host tests/integration/trainer_host.cpp)
  target_compile_definitions(trainer_host PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_options(trainer_host PRIVATE -municode ${KT_V2_WIN_LINK})
  target_link_libraries(trainer_host PRIVATE d3d12 dxgi dxguid user32)
  add_library(fake_kcdmp_client SHARED tests/integration/fake_kcdmp_client.cpp)
  set_target_properties(fake_kcdmp_client PROPERTIES PREFIX "" OUTPUT_NAME "KcdMp_client"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/smoke-fixtures")
  target_link_options(fake_kcdmp_client PRIVATE ${KT_V2_WIN_LINK})
endif()
