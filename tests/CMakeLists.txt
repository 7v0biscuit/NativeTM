find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME check_no_game_data_tests
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_check_no_game_data.py)
endif()

add_executable(test_testing testing_selftest.cpp)
add_test(NAME testing_selftest COMMAND test_testing)

foreach(t exe mips disc config analysis emit mods capture)
  add_executable(test_recomp_${t} recomp/test_${t}.cpp)
  target_link_libraries(test_recomp_${t} PRIVATE nativetm_recomp_lib)
  add_test(NAME recomp_${t} COMMAND test_recomp_${t})
endforeach()

add_executable(test_disc_tracks disc/test_disc_tracks.cpp)
target_link_libraries(test_disc_tracks PRIVATE nativetm_disc)
add_test(NAME disc_tracks COMMAND test_disc_tracks)
add_executable(test_file_mods disc/test_file_mods.cpp)
target_link_libraries(test_file_mods PRIVATE nativetm_disc)
add_test(NAME disc_file_mods COMMAND test_file_mods)

add_executable(test_runtime runtime/test_runtime.cpp)
target_link_libraries(test_runtime PRIVATE nativetm_runtime)
add_test(NAME runtime COMMAND test_runtime)
add_executable(test_capture runtime/test_capture.cpp)
target_link_libraries(test_capture PRIVATE nativetm_runtime)
add_test(NAME capture COMMAND test_capture)
add_executable(test_resample runtime/test_resample.cpp)
target_link_libraries(test_resample PRIVATE nativetm_runtime)
add_test(NAME resample COMMAND test_resample)
add_executable(test_bios runtime/test_bios.cpp)
target_link_libraries(test_bios PRIVATE nativetm_runtime)
add_test(NAME bios COMMAND test_bios)
add_executable(test_bios_card runtime/test_bios_card.cpp)
target_link_libraries(test_bios_card PRIVATE nativetm_runtime)
add_test(NAME bios_card COMMAND test_bios_card)
add_executable(test_dma runtime/test_dma.cpp)
target_link_libraries(test_dma PRIVATE nativetm_runtime nativetm_gpu)
add_test(NAME dma COMMAND test_dma)
add_executable(test_cdrom runtime/test_cdrom.cpp)
target_link_libraries(test_cdrom PRIVATE nativetm_runtime nativetm_disc)
add_test(NAME cdrom COMMAND test_cdrom)
add_executable(test_own_view runtime/test_own_view.cpp)
target_link_libraries(test_own_view PRIVATE nativetm_runtime)
add_test(NAME runtime_own_view COMMAND test_own_view)
add_executable(test_menu_script runtime/test_menu_script.cpp)
target_link_libraries(test_menu_script PRIVATE nativetm_runtime)
add_test(NAME runtime_menu_script COMMAND test_menu_script)
add_executable(test_imports runtime/test_imports.cpp)
target_link_libraries(test_imports PRIVATE nativetm_runtime)
add_test(NAME runtime_imports COMMAND test_imports)
add_executable(test_show runtime/test_show.cpp)
target_link_libraries(test_show PRIVATE nativetm_runtime nativetm_gpu)
add_test(NAME runtime_show COMMAND test_show)
add_executable(test_stats runtime/test_stats.cpp)
target_link_libraries(test_stats PRIVATE nativetm_runtime)
add_test(NAME runtime_stats COMMAND test_stats)
add_executable(test_result runtime/test_result.cpp)
target_link_libraries(test_result PRIVATE nativetm_runtime)
add_test(NAME runtime_result COMMAND test_result)

add_executable(test_pad runtime/test_pad.cpp)
target_link_libraries(test_pad PRIVATE nativetm_runtime)
add_test(NAME pad COMMAND test_pad)
add_executable(test_spu runtime/test_spu.cpp)
target_link_libraries(test_spu PRIVATE nativetm_runtime)
add_test(NAME spu COMMAND test_spu)
add_executable(test_mdec runtime/test_mdec.cpp)
target_link_libraries(test_mdec PRIVATE nativetm_runtime)
add_test(NAME mdec COMMAND test_mdec)
add_executable(test_wav runtime/test_wav.cpp)
target_link_libraries(test_wav PRIVATE nativetm_runtime)
add_test(NAME wav COMMAND test_wav)
add_executable(test_input_script runtime/test_input_script.cpp)
target_link_libraries(test_input_script PRIVATE nativetm_runtime)
add_test(NAME input_script COMMAND test_input_script)
add_executable(test_timing runtime/test_timing.cpp)
target_link_libraries(test_timing PRIVATE nativetm_runtime)
add_test(NAME timing COMMAND test_timing)

add_library(nativetm_ref_interp STATIC ref_interp/interp.c)
target_include_directories(nativetm_ref_interp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ref_interp)
target_link_libraries(nativetm_ref_interp PUBLIC nativetm_runtime)

add_executable(test_interp ref_interp/test_interp.cpp)
target_link_libraries(test_interp PRIVATE nativetm_ref_interp)
add_test(NAME ref_interp COMMAND test_interp)

add_test(NAME cli_without_arguments_fails COMMAND nativetm-recomp)
set_tests_properties(cli_without_arguments_fails PROPERTIES WILL_FAIL TRUE)
add_test(NAME cli_missing_exe_fails COMMAND nativetm-recomp recompile --exe does-not-exist --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out)
set_tests_properties(cli_missing_exe_fails PROPERTIES WILL_FAIL TRUE)

# A code mod built into a recompiled program: it wraps the entry function and
# calls the original, so the program must still match the interpreter.
set(mod_exe ${CMAKE_CURRENT_BINARY_DIR}/e2e/calls_mod.exe)
set(mod_gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/calls_mod_gen)
add_custom_command(
  OUTPUT ${mod_exe}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/e2e
  COMMAND make_test_exes calls ${mod_exe}
  DEPENDS make_test_exes)
add_custom_command(
  OUTPUT ${mod_gen}/recomp_all.c
  BYPRODUCTS ${mod_gen}/recomp.h ${mod_gen}/recomp_funcs.c ${mod_gen}/recomp_code_000.c ${mod_gen}/mod_wrap_entry.c
             ${mod_gen}/mod_wrap_again.c
  COMMAND nativetm-recomp recompile --exe ${mod_exe} --out ${mod_gen} --mods ${CMAKE_CURRENT_SOURCE_DIR}/e2e/mods
  DEPENDS nativetm-recomp ${mod_exe} ${CMAKE_CURRENT_SOURCE_DIR}/e2e/mods/wrap_entry.c
          ${CMAKE_CURRENT_SOURCE_DIR}/e2e/mods/wrap_again.c
  COMMENT "Recompiling test program calls with a code mod")
add_executable(e2e_calls_mod e2e/compare_main.c ${mod_gen}/recomp_all.c)
target_include_directories(e2e_calls_mod PRIVATE ${mod_gen})
target_link_libraries(e2e_calls_mod PRIVATE nativetm_ref_interp nativetm_runtime)
add_test(NAME e2e_calls_mod COMMAND e2e_calls_mod ${mod_exe})
add_test(NAME e2e_mods_stack COMMAND e2e_calls_mod ${mod_exe})
set_tests_properties(e2e_mods_stack PROPERTIES PASS_REGULAR_EXPRESSION "wrap_again ran")

# End-to-end: build each synthetic program, recompile it, and compare the
# recompiled code against the reference interpreter.
add_executable(make_test_exes programs/make_test_exes.cpp programs/programs.cpp)

set(NATIVETM_E2E_PROGRAMS alu branches memory calls indirect bios early_exit)
foreach(prog ${NATIVETM_E2E_PROGRAMS})
  set(exe ${CMAKE_CURRENT_BINARY_DIR}/e2e/${prog}.exe)
  set(gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/${prog}_gen)
  add_custom_command(
    OUTPUT ${exe}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/e2e
    COMMAND make_test_exes ${prog} ${exe}
    DEPENDS make_test_exes
    COMMENT "Building test program ${prog}")
  add_custom_command(
    OUTPUT ${gen}/recomp_all.c
    BYPRODUCTS ${gen}/recomp.h ${gen}/recomp_funcs.c ${gen}/recomp_code_000.c
    COMMAND nativetm-recomp recompile --exe ${exe} --out ${gen}
    DEPENDS nativetm-recomp ${exe}
    COMMENT "Recompiling test program ${prog}")
  add_executable(e2e_${prog} e2e/compare_main.c ${gen}/recomp_all.c)
  target_include_directories(e2e_${prog} PRIVATE ${gen})
  target_link_libraries(e2e_${prog} PRIVATE nativetm_ref_interp nativetm_runtime)
  if(NOT MSVC)
    target_compile_options(e2e_${prog} PRIVATE -Wno-unused-label)
  endif()
  add_test(NAME e2e_${prog} COMMAND e2e_${prog} ${exe})
endforeach()

# A program that links code modules into memory itself, at two addresses.
add_executable(make_module_program recomp/make_module_program.cpp)
set(modules ${CMAKE_CURRENT_BINARY_DIR}/e2e/modules)
add_custom_command(
  OUTPUT ${modules}/GAME.EXE
  BYPRODUCTS ${modules}/config.toml ${modules}/DATA/MAIN.MR
  COMMAND make_module_program ${modules}
  DEPENDS make_module_program)
set(modules_code ${modules}/gen/recomp_all.c ${modules}/gen/unit_part/recomp_funcs.c ${modules}/gen/unit_part/recomp_code_000.c)
add_custom_command(
  OUTPUT ${modules_code}
  COMMAND nativetm-recomp recompile ${modules}/config.toml
  DEPENDS nativetm-recomp ${modules}/GAME.EXE)
add_executable(e2e_modules e2e/modules_main.c ${modules_code})
target_link_libraries(e2e_modules PRIVATE nativetm_runtime)
if(NOT MSVC)
  target_compile_options(e2e_modules PRIVATE -Wno-unused-label)
endif()
add_test(NAME e2e_modules COMMAND e2e_modules ${modules}/GAME.EXE)

# The game launcher (src/runtime/main_game.c), linked against a recompiled test
# program: run it with the executable, and with a folder holding SYSTEM.CNF.
set(launcher_exe ${CMAKE_CURRENT_BINARY_DIR}/e2e/calls.exe)
set(launcher_gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/calls_gen)
set(launcher_disc ${CMAKE_CURRENT_BINARY_DIR}/launcher_disc)
file(MAKE_DIRECTORY ${launcher_disc}/BIN)
file(WRITE ${launcher_disc}/SYSTEM.CNF "BOOT = cdrom:\\BIN\\TEST.EXE;1\r\nTCB = 4\r\n")
add_custom_command(
  OUTPUT ${launcher_disc}/BIN/TEST.EXE
  COMMAND ${CMAKE_COMMAND} -E copy ${launcher_exe} ${launcher_disc}/BIN/TEST.EXE
  DEPENDS ${launcher_exe})
add_executable(launcher_test ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c ${launcher_gen}/recomp_all.c
               ${launcher_disc}/BIN/TEST.EXE)
set_source_files_properties(${launcher_disc}/BIN/TEST.EXE PROPERTIES HEADER_FILE_ONLY TRUE)
target_include_directories(launcher_test PRIVATE ${launcher_gen})
target_link_libraries(launcher_test PRIVATE nativetm_runtime)
if(NOT MSVC)
  target_compile_options(launcher_test PRIVATE -Wno-unused-label)
endif()
add_test(NAME launcher_runs_executable COMMAND launcher_test --headless ${launcher_exe})

# The launcher with the never-ending spin program: two runs must give the same
# state hashes (the determinism check; CI also compares them across systems).
set(spin_exe ${CMAKE_CURRENT_BINARY_DIR}/e2e/spin.exe)
set(spin_gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/spin_gen)
add_custom_command(
  OUTPUT ${spin_exe}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/e2e
  COMMAND make_test_exes spin ${spin_exe}
  DEPENDS make_test_exes
  COMMENT "Building test program spin")
add_custom_command(
  OUTPUT ${spin_gen}/recomp_all.c
  BYPRODUCTS ${spin_gen}/recomp.h ${spin_gen}/recomp_funcs.c ${spin_gen}/recomp_code_000.c
  COMMAND nativetm-recomp recompile --exe ${spin_exe} --out ${spin_gen}
  DEPENDS nativetm-recomp ${spin_exe}
  COMMENT "Recompiling test program spin")
add_executable(launcher_spin ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c ${spin_gen}/recomp_all.c)
target_include_directories(launcher_spin PRIVATE ${spin_gen})
target_link_libraries(launcher_spin PRIVATE nativetm_runtime)
if(NOT MSVC)
  target_compile_options(launcher_spin PRIVATE -Wno-unused-label)
endif()
# The launcher with the pretend-match duel program, recompiled with a result
# reader: it must report the controller that pressed Cross more often.
set(duel_exe ${CMAKE_CURRENT_BINARY_DIR}/e2e/duel.exe)
set(duel_gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/duel_gen)
add_custom_command(
  OUTPUT ${duel_exe}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/e2e
  COMMAND make_test_exes duel ${duel_exe}
  DEPENDS make_test_exes
  COMMENT "Building test program duel")
add_custom_command(
  OUTPUT ${duel_gen}/recomp_all.c
  BYPRODUCTS ${duel_gen}/recomp.h ${duel_gen}/recomp_funcs.c ${duel_gen}/recomp_code_000.c
  COMMAND nativetm-recomp recompile --exe ${duel_exe} --out ${duel_gen}
          --result-over "u8 0x801F0000 == 1" --result-winner "u8 0x801F0001"
  DEPENDS nativetm-recomp ${duel_exe}
  COMMENT "Recompiling test program duel")
add_executable(launcher_duel ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c ${duel_gen}/recomp_all.c)
target_include_directories(launcher_duel PRIVATE ${duel_gen})
target_link_libraries(launcher_duel PRIVATE nativetm_runtime)
if(NOT MSVC)
  target_compile_options(launcher_duel PRIVATE -Wno-unused-label)
endif()

# The same program read through one condition per controller (winner_1 and
# winner_2) instead of a single winner value.
set(duel_split_gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/duel_split_gen)
add_custom_command(
  OUTPUT ${duel_split_gen}/recomp_all.c
  BYPRODUCTS ${duel_split_gen}/recomp.h ${duel_split_gen}/recomp_funcs.c ${duel_split_gen}/recomp_code_000.c
  COMMAND nativetm-recomp recompile --exe ${duel_exe} --out ${duel_split_gen}
          --result-over "u8 0x801F0000 != 2" --result-winner-1 "u8 0x801F0001 == 1"
          --result-winner-2 "u8 0x801F0001 == 2"
  DEPENDS nativetm-recomp ${duel_exe}
  COMMENT "Recompiling test program duel (per-controller result)")
add_executable(launcher_duel_split ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c ${duel_split_gen}/recomp_all.c)
target_include_directories(launcher_duel_split PRIVATE ${duel_split_gen})
target_link_libraries(launcher_duel_split PRIVATE nativetm_runtime)
if(NOT MSVC)
  target_compile_options(launcher_duel_split PRIVATE -Wno-unused-label)
endif()

# The same program with a split view that is up from frame 300 (own view).
set(duel_view_gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/duel_view_gen)
add_custom_command(
  OUTPUT ${duel_view_gen}/recomp_all.c
  BYPRODUCTS ${duel_view_gen}/recomp.h ${duel_view_gen}/recomp_funcs.c ${duel_view_gen}/recomp_code_000.c
  COMMAND nativetm-recomp recompile --exe ${duel_exe} --out ${duel_view_gen}
          --online-split top-bottom --online-split-when "u8 0x801F0000 == 1"
  DEPENDS nativetm-recomp ${duel_exe}
  COMMENT "Recompiling test program duel (split view)")
add_executable(launcher_duel_view ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c ${duel_view_gen}/recomp_all.c)
target_include_directories(launcher_duel_view PRIVATE ${duel_view_gen})
target_link_libraries(launcher_duel_view PRIVATE nativetm_runtime)
if(NOT MSVC)
  target_compile_options(launcher_duel_view PRIVATE -Wno-unused-label)
endif()

if(Python3_FOUND)
  add_test(NAME launcher_own_view
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/runtime/own_view.py
                   $<TARGET_FILE:launcher_duel_view> $<TARGET_FILE:launcher_duel> ${duel_exe})
  add_test(NAME launcher_reports_result
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/runtime/duel.py
                   $<TARGET_FILE:launcher_duel> ${duel_exe} $<TARGET_FILE:launcher_spin> ${spin_exe})
  add_test(NAME launcher_reports_result_per_controller
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/runtime/duel.py
                   $<TARGET_FILE:launcher_duel_split> ${duel_exe} $<TARGET_FILE:launcher_spin> ${spin_exe})
  add_test(NAME launcher_same_hashes_twice
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/net/same_twice.py
                   $<TARGET_FILE:launcher_spin> ${spin_exe})
  if(NATIVETM_WINDOW)
    add_test(NAME window_same_at_every_rate
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/platform/timing_settings.py
                     $<TARGET_FILE:launcher_spin> ${spin_exe})
    set_tests_properties(window_same_at_every_rate PROPERTIES RUN_SERIAL TRUE TIMEOUT 200)
  endif()
  # Two copies online over UDP on localhost.
  foreach(mode in_sync desync peer_lost nobody_hosting other_game)
    add_test(NAME net_pair_${mode}
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/net/pair.py ${mode}
                     $<TARGET_FILE:launcher_spin> ${spin_exe})
  endforeach()
  # Mods are off online: from a disc, since file mods need one.
  set(spin_image ${CMAKE_CURRENT_BINARY_DIR}/spin_image)
  add_custom_command(
    OUTPUT ${spin_image}/test.cue ${spin_image}/test.bin
    COMMAND make_test_disc ${spin_image} ${spin_exe}
    DEPENDS make_test_disc ${spin_exe})
  add_custom_target(spin_image_files ALL DEPENDS ${spin_image}/test.cue)
  add_test(NAME net_pair_mods_off
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/net/pair.py mods_off
                   $<TARGET_FILE:launcher_spin> ${spin_image}/test.cue)
endif()
set_tests_properties(launcher_runs_executable PROPERTIES PASS_REGULAR_EXPRESSION "game code returned")
add_test(NAME launcher_reads_system_cnf COMMAND launcher_test --headless ${launcher_disc})
set_tests_properties(launcher_reads_system_cnf PROPERTIES PASS_REGULAR_EXPRESSION "BIN/TEST.EXE")
# Booting from a disc image instead of an extracted folder.
add_executable(make_test_disc disc/make_test_disc.cpp)
set(launcher_image ${CMAKE_CURRENT_BINARY_DIR}/launcher_image)
add_custom_command(
  OUTPUT ${launcher_image}/test.cue ${launcher_image}/test.bin
  COMMAND make_test_disc ${launcher_image} ${launcher_exe}
  DEPENDS make_test_disc ${launcher_exe})
add_custom_target(launcher_image_files ALL DEPENDS ${launcher_image}/test.cue)
# File mods reach the disc the game reads; what can't be used is named.
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/file_mods/BIN/NOT_THERE.DAT "x")
# A game with code mods built in refuses online matches.
add_executable(launcher_mod ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c ${mod_gen}/recomp_all.c)
target_include_directories(launcher_mod PRIVATE ${mod_gen})
target_link_libraries(launcher_mod PRIVATE nativetm_runtime)
if(NOT MSVC)
  target_compile_options(launcher_mod PRIVATE -Wno-unused-label)
endif()
add_test(NAME launcher_no_code_mods_online
         COMMAND launcher_mod --headless --net-join 127.0.0.1:9 ${mod_exe})
set_tests_properties(launcher_no_code_mods_online PROPERTIES PASS_REGULAR_EXPRESSION "online: this copy of the game has code mods built in")
add_test(NAME launcher_reads_file_mods
         COMMAND launcher_test --headless --file-mods ${CMAKE_CURRENT_BINARY_DIR}/file_mods ${launcher_image}/test.cue)
set_tests_properties(launcher_reads_file_mods PROPERTIES
                     PASS_REGULAR_EXPRESSION "the disc has no BIN/NOT_THERE.DAT")

add_test(NAME launcher_boots_from_disc_image COMMAND launcher_test --headless ${launcher_image}/test.cue)
set_tests_properties(launcher_boots_from_disc_image PROPERTIES
                     PASS_REGULAR_EXPRESSION "loading BIN/TEST.EXE from the disc image")
add_test(NAME launcher_runs_from_disc_image COMMAND launcher_test --headless ${launcher_image}/test.cue)
set_tests_properties(launcher_runs_from_disc_image PROPERTIES PASS_REGULAR_EXPRESSION "game code returned")
add_test(NAME launcher_folder_has_no_disc COMMAND launcher_test --headless ${launcher_disc})
set_tests_properties(launcher_folder_has_no_disc PROPERTIES PASS_REGULAR_EXPRESSION "no disc image")
add_test(NAME launcher_rejects_missing_file COMMAND launcher_test ${CMAKE_CURRENT_BINARY_DIR}/nope.exe)
set_tests_properties(launcher_rejects_missing_file PROPERTIES WILL_FAIL TRUE)

foreach(t gpu_state gp0 soft_renderer frame predict motion texkey)
  add_executable(test_${t} gpu/test_${t}.cpp)
  target_link_libraries(test_${t} PRIVATE nativetm_gpu)
  add_test(NAME ${t} COMMAND test_${t})
endforeach()
add_executable(test_texdump gpu/test_texdump.cpp)
target_link_libraries(test_texdump PRIVATE nativetm_gpu)
target_include_directories(test_texdump PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
add_test(NAME texdump COMMAND test_texdump)
add_executable(test_texpack gpu/test_texpack.cpp)
target_link_libraries(test_texpack PRIVATE nativetm_gpu)
target_include_directories(test_texpack PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
add_test(NAME texpack COMMAND test_texpack)

# Headless launcher: a program that draws a rectangle through a DMA linked
# list every frame; the second dumped frame must show it.
set(display_exe ${CMAKE_CURRENT_BINARY_DIR}/e2e/display.exe)
set(display_gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/display_gen)
add_custom_command(
  OUTPUT ${display_exe}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/e2e
  COMMAND make_test_exes display ${display_exe}
  DEPENDS make_test_exes
  COMMENT "Building test program display")
add_custom_command(
  OUTPUT ${display_gen}/recomp_all.c
  BYPRODUCTS ${display_gen}/recomp.h ${display_gen}/recomp_funcs.c ${display_gen}/recomp_code_000.c
  COMMAND nativetm-recomp recompile --exe ${display_exe} --out ${display_gen}
  DEPENDS nativetm-recomp ${display_exe}
  COMMENT "Recompiling test program display")
add_executable(display_test ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c ${display_gen}/recomp_all.c)
target_include_directories(display_test PRIVATE ${display_gen})
target_link_libraries(display_test PRIVATE nativetm_runtime)
if(NOT MSVC)
  target_compile_options(display_test PRIVATE -Wno-unused-label)
endif()
add_executable(check_bmp gpu/check_bmp.cpp)
add_executable(check_wav gpu/check_wav.cpp)

set(headless_dump ${CMAKE_CURRENT_BINARY_DIR}/headless_dump)
# Unrounded vertex positions: on by default only for hardware renderers above 1x.
add_test(NAME precise_off_for_software COMMAND display_test --headless --renderer software --frames 1 ${display_exe})
set_tests_properties(precise_off_for_software PROPERTIES PASS_REGULAR_EXPRESSION "precise vertices off")
add_test(NAME precise_forced_off_with_software COMMAND display_test --headless --renderer software --precise-vertices on --frames 1 ${display_exe})
set_tests_properties(precise_forced_off_with_software PROPERTIES PASS_REGULAR_EXPRESSION "precise vertices need a hardware renderer")
# Memory cards: files the launcher creates (formatted) and keeps.
add_test(NAME launcher_memory_cards
         COMMAND display_test --headless --renderer software --frames 1
                 --memcard1 ${CMAKE_CURRENT_BINARY_DIR}/card_one.mcd --memcard2 none ${display_exe})
set_tests_properties(launcher_memory_cards PROPERTIES
                     PASS_REGULAR_EXPRESSION "memory card 1: [^\n]*card_one.mcd[^\n]*\n[^\n]*memory card 2: none")
# Sound: the test program plays a looping tone; --dump-audio saves it.
add_test(NAME launcher_dump_audio
         COMMAND display_test --headless --renderer software --frames 60
                 --dump-audio ${CMAKE_CURRENT_BINARY_DIR}/tone.wav ${display_exe})
set_tests_properties(launcher_dump_audio PROPERTIES FIXTURES_SETUP tone_wav PASS_REGULAR_EXPRESSION "saving sound to")
add_test(NAME launcher_dump_audio_has_tone COMMAND check_wav ${CMAKE_CURRENT_BINARY_DIR}/tone.wav 0.9 1000)
set_tests_properties(launcher_dump_audio_has_tone PROPERTIES FIXTURES_REQUIRED tone_wav)
add_test(NAME launcher_rejects_unwritable_audio
         COMMAND display_test --headless --frames 1 --dump-audio ${CMAKE_CURRENT_BINARY_DIR}/no/such/dir/x.wav ${display_exe})
set_tests_properties(launcher_rejects_unwritable_audio PROPERTIES WILL_FAIL TRUE)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/good_input.txt "1 start\n2 none\n")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/bad_input.txt "1 jump\n")
add_test(NAME launcher_input_script
         COMMAND display_test --headless --renderer software --frames 3 --input ${CMAKE_CURRENT_BINARY_DIR}/good_input.txt
                 ${display_exe})
set_tests_properties(launcher_input_script PROPERTIES PASS_REGULAR_EXPRESSION "input script: 2 steps")
add_test(NAME launcher_rejects_bad_input_script
         COMMAND display_test --headless --frames 1 --input ${CMAKE_CURRENT_BINARY_DIR}/bad_input.txt ${display_exe})
set_tests_properties(launcher_rejects_bad_input_script PROPERTIES WILL_FAIL TRUE)
add_test(NAME launcher_widescreen
         COMMAND display_test --headless --renderer software --frames 1 --widescreen on ${display_exe})
set_tests_properties(launcher_widescreen PROPERTIES PASS_REGULAR_EXPRESSION "widescreen on \\(16:9\\)")
add_test(NAME launcher_rejects_bad_widescreen COMMAND display_test --widescreen maybe ${display_exe})
set_tests_properties(launcher_rejects_bad_widescreen PROPERTIES WILL_FAIL TRUE)
add_test(NAME launcher_cpu_speed
         COMMAND display_test --headless --renderer software --frames 1 --cpu-speed 2 ${display_exe})
set_tests_properties(launcher_cpu_speed PROPERTIES PASS_REGULAR_EXPRESSION "cpu speed 2x")
add_test(NAME launcher_logic60_cpu_speed
         COMMAND display_test --headless --renderer software --frames 1 --game-logic 60 ${display_exe})
set_tests_properties(launcher_logic60_cpu_speed PROPERTIES PASS_REGULAR_EXPRESSION "cpu speed 8x")
add_test(NAME launcher_logic60_keeps_chosen_cpu_speed
         COMMAND display_test --headless --renderer software --frames 1 --game-logic 60 --cpu-speed 2 ${display_exe})
set_tests_properties(launcher_logic60_keeps_chosen_cpu_speed PROPERTIES PASS_REGULAR_EXPRESSION "cpu speed 2x")
add_test(NAME launcher_rejects_bad_cpu_speed COMMAND display_test --cpu-speed 9 ${display_exe})
set_tests_properties(launcher_rejects_bad_cpu_speed PROPERTIES WILL_FAIL TRUE)
add_test(NAME launcher_rejects_bad_frame_limit COMMAND display_test --frame-limit maybe ${display_exe})
set_tests_properties(launcher_rejects_bad_frame_limit PROPERTIES WILL_FAIL TRUE)
add_test(NAME launcher_rejects_bad_precise COMMAND display_test --precise-vertices maybe ${display_exe})
set_tests_properties(launcher_rejects_bad_precise PROPERTIES WILL_FAIL TRUE)
add_test(NAME headless_clean COMMAND ${CMAKE_COMMAND} -E remove_directory ${headless_dump})
set_tests_properties(headless_clean PROPERTIES FIXTURES_SETUP headless_clean)
add_test(NAME headless_run COMMAND display_test --headless --renderer software --frames 2 --dump ${headless_dump}/nested
                                  ${display_exe})
set_tests_properties(headless_run PROPERTIES FIXTURES_REQUIRED headless_clean FIXTURES_SETUP headless_frames
                     PASS_REGULAR_EXPRESSION "stopped after 2 frames")
add_test(NAME headless_frame_shows_rectangle
         COMMAND check_bmp ${headless_dump}/nested/frame_0002.bmp 120 95 00FF00 100 80 00FF00 139 109 00FF00
                 99 80 000000 140 95 000000 10 10 000000)
set_tests_properties(headless_frame_shows_rectangle PROPERTIES FIXTURES_REQUIRED headless_frames)
# --dump-every 2 keeps only even frames.
add_test(NAME headless_dump_every COMMAND display_test --headless --renderer software --frames 4 --dump-every 2
                                          --dump ${headless_dump}/every ${display_exe})
set_tests_properties(headless_dump_every PROPERTIES FIXTURES_REQUIRED headless_clean FIXTURES_SETUP headless_every
                     PASS_REGULAR_EXPRESSION "stopped after 4 frames")
add_test(NAME headless_dump_every_keeps_even COMMAND check_bmp ${headless_dump}/every/frame_0004.bmp 120 95 00FF00)
set_tests_properties(headless_dump_every_keeps_even PROPERTIES FIXTURES_REQUIRED headless_every)
add_test(NAME headless_dump_every_skips_odd COMMAND check_bmp ${headless_dump}/every/frame_0003.bmp 120 95 00FF00)
set_tests_properties(headless_dump_every_skips_odd PROPERTIES FIXTURES_REQUIRED headless_every WILL_FAIL TRUE)
add_test(NAME launcher_rejects_unknown_renderer COMMAND display_test --renderer opengl ${display_exe})
set_tests_properties(launcher_rejects_unknown_renderer PROPERTIES WILL_FAIL TRUE)
add_test(NAME launcher_rejects_bad_scale COMMAND display_test --scale 9 ${display_exe})
set_tests_properties(launcher_rejects_bad_scale PROPERTIES WILL_FAIL TRUE)

# The same program drawn by the Vulkan backend at 2x: the dumped frame (read
# back to the console's resolution) shows the same pixels. Skipped without a
# Vulkan device.
if(NATIVETM_VULKAN)
  add_test(NAME vulkan_frame_shows_rectangle
           COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe}
                   -DCHECK=$<TARGET_FILE:check_bmp> -DDIR=${CMAKE_CURRENT_BINARY_DIR}/vulkan_dump
                   -DRENDERER=vulkan -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/backend_frame.cmake)
  set_tests_properties(vulkan_frame_shows_rectangle PROPERTIES
                       SKIP_REGULAR_EXPRESSION "Vulkan is not available on this machine")
  # A graphics card that stops answering: the renderer starts again and the
  # picture is still right.
  add_test(NAME vulkan_comes_back_after_the_card_is_lost
           COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe} -DLOSE=1
                   -DCHECK=$<TARGET_FILE:check_bmp> -DDIR=${CMAKE_CURRENT_BINARY_DIR}/vulkan_lost
                   -DRENDERER=vulkan -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/backend_frame.cmake)
  set_tests_properties(vulkan_comes_back_after_the_card_is_lost PROPERTIES
                       ENVIRONMENT "NATIVETM_TEST_LOSE_GPU=2"
                       SKIP_REGULAR_EXPRESSION "Vulkan is not available on this machine")
endif()

# The same with Direct3D 12 (CI uses the WARP software device), and the
# default order falling through to a working renderer when Direct3D 12 has no
# device: the environment clears NATIVETM_D3D12_WARP, so a runner without a
# graphics card moves on to Vulkan or software and still draws the frame.
if(NATIVETM_D3D12)
  add_test(NAME dx12_frame_shows_rectangle
           COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe}
                   -DCHECK=$<TARGET_FILE:check_bmp> -DDIR=${CMAKE_CURRENT_BINARY_DIR}/dx12_dump
                   -DRENDERER=dx12 -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/backend_frame.cmake)
  set_tests_properties(dx12_frame_shows_rectangle PROPERTIES
                       SKIP_REGULAR_EXPRESSION "Direct3D 12 is not available on this machine")
  add_test(NAME dx12_comes_back_after_the_card_is_lost
           COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe} -DLOSE=1
                   -DCHECK=$<TARGET_FILE:check_bmp> -DDIR=${CMAKE_CURRENT_BINARY_DIR}/dx12_lost
                   -DRENDERER=dx12 -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/backend_frame.cmake)
  set_tests_properties(dx12_comes_back_after_the_card_is_lost PROPERTIES
                       ENVIRONMENT "NATIVETM_TEST_LOSE_GPU=2"
                       SKIP_REGULAR_EXPRESSION "Direct3D 12 is not available on this machine")
  add_test(NAME launcher_falls_back
           COMMAND display_test --headless --frames 2 ${display_exe})
  set_tests_properties(launcher_falls_back PROPERTIES
                       ENVIRONMENT "NATIVETM_D3D12_WARP=0"
                       PASS_REGULAR_EXPRESSION "stopped after 2 frames")
endif()

if(NATIVETM_VULKAN)
  add_executable(test_vk_renderer gpu/test_vk_renderer.cpp)
  target_compile_definitions(test_vk_renderer PRIVATE NATIVETM_TEST_VULKAN)
  target_link_libraries(test_vk_renderer PRIVATE nativetm_gpu_vulkan)
  add_test(NAME vk_renderer COMMAND test_vk_renderer)
  set_tests_properties(vk_renderer PROPERTIES SKIP_RETURN_CODE 77)
  # The scene tests are shared with Direct3D 12: test_hw_X.cpp -> test_vk_X.
  foreach(t vram draw texture blend)
    add_executable(test_vk_${t} gpu/test_hw_${t}.cpp)
    target_compile_definitions(test_vk_${t} PRIVATE NATIVETM_TEST_VULKAN)
    target_link_libraries(test_vk_${t} PRIVATE nativetm_gpu_vulkan)
    target_include_directories(test_vk_${t} PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
    add_test(NAME vk_${t} COMMAND test_vk_${t})
    set_tests_properties(vk_${t} PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()
  # The same programs under Khronos's validation layer, where it is installed:
  # any mistake it reports fails the test, even one a driver lets through.
  find_file(NATIVETM_VK_VALIDATION VkLayer_khronos_validation.json
            PATHS /usr/share/vulkan/explicit_layer.d /usr/local/share/vulkan/explicit_layer.d NO_DEFAULT_PATH)
  if(NATIVETM_VK_VALIDATION)
    foreach(t renderer vram draw texture blend)
      add_test(NAME vk_${t}_validated COMMAND test_vk_${t})
      set_tests_properties(vk_${t}_validated PROPERTIES SKIP_RETURN_CODE 77
                           ENVIRONMENT "VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation"
                           FAIL_REGULAR_EXPRESSION "Validation Error")
    endforeach()
  endif()
endif()

if(NATIVETM_D3D12)
  add_executable(test_dx_renderer gpu/test_dx_renderer.cpp)
  target_compile_definitions(test_dx_renderer PRIVATE NATIVETM_TEST_D3D12)
  target_link_libraries(test_dx_renderer PRIVATE nativetm_gpu_d3d12)
  add_test(NAME dx_renderer COMMAND test_dx_renderer)
  set_tests_properties(dx_renderer PROPERTIES SKIP_RETURN_CODE 77)
  foreach(t vram draw texture blend)
    add_executable(test_dx_${t} gpu/test_hw_${t}.cpp)
    target_compile_definitions(test_dx_${t} PRIVATE NATIVETM_TEST_D3D12)
    target_link_libraries(test_dx_${t} PRIVATE nativetm_gpu_d3d12)
    target_include_directories(test_dx_${t} PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
    add_test(NAME dx_${t} COMMAND test_dx_${t})
    set_tests_properties(dx_${t} PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()
endif()

# Every compiled Vulkan shader must pass the SPIR-V validator (when installed).
if(NATIVETM_VULKAN)
  find_program(NATIVETM_SPIRV_VAL spirv-val)
  if(NATIVETM_SPIRV_VAL)
    add_test(NAME vk_shaders_valid
             COMMAND ${CMAKE_COMMAND} -DVAL=${NATIVETM_SPIRV_VAL} -DDIR=${PROJECT_BINARY_DIR}/src/gpu/vulkan/shaders
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/validate_spirv.cmake)
  endif()
endif()

add_executable(test_window platform/test_window.cpp)
target_link_libraries(test_window PRIVATE nativetm_window_fit)
add_test(NAME window_fit COMMAND test_window)
add_executable(test_pad_map platform/test_pad_map.cpp)
target_link_libraries(test_pad_map PRIVATE nativetm_window_fit)
add_test(NAME pad_map COMMAND test_pad_map)
add_executable(test_pacer platform/test_pacer.cpp)
target_link_libraries(test_pacer PRIVATE nativetm_window_fit)
add_test(NAME pacer COMMAND test_pacer)
if(NATIVETM_VULKAN OR NATIVETM_D3D12)
  add_executable(test_hw_pixels gpu/test_hw_pixels.cpp)
  target_link_libraries(test_hw_pixels PRIVATE nativetm_gpu_hw)
  add_test(NAME hw_pixels COMMAND test_hw_pixels)
endif()
add_executable(test_frame_stats platform/test_frame_stats.cpp)
target_link_libraries(test_frame_stats PRIVATE nativetm_window_fit)
add_test(NAME frame_stats COMMAND test_frame_stats)
add_executable(test_audio_sync platform/test_audio_sync.cpp)
target_link_libraries(test_audio_sync PRIVATE nativetm_window_fit)
add_test(NAME audio_sync COMMAND test_audio_sync)

# The window (SDL3): the picture is drawn by each renderer into a 4:3 window.
if(NATIVETM_WINDOW)
  foreach(r software vulkan dx12)
    if((r STREQUAL "vulkan" AND NOT NATIVETM_VULKAN) OR (r STREQUAL "dx12" AND NOT NATIVETM_D3D12))
      continue()
    endif()
    add_test(NAME window_shows_rectangle_${r}
             COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe}
                     -DCHECK=$<TARGET_FILE:check_bmp> -DSHOT=${CMAKE_CURRENT_BINARY_DIR}/window_${r}.bmp
                     -DRENDERER=${r} -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/window_frame.cmake)
    # macOS's CI machines cannot open even SDL's offscreen window (it needs
    # OpenGL there); the window is only checked where it can open.
    set(skip "is not available on this machine")
    if(APPLE)
      set(skip "${skip};cannot open a window")
    endif()
    set_tests_properties(window_shows_rectangle_${r} PROPERTIES SKIP_REGULAR_EXPRESSION "${skip}")
  endforeach()
  foreach(c settings shot)
    add_test(NAME ingame_menu_run_${c}
             COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe}
                     -DCHECK=$<TARGET_FILE:check_bmp> -DDIR=${CMAKE_CURRENT_BINARY_DIR}/ingame -DCASE=${c}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/ingame/menu_run.cmake)
    set_tests_properties(ingame_menu_run_${c} PROPERTIES SKIP_REGULAR_EXPRESSION "cannot open a window")
  endforeach()
  if(NATIVETM_VULKAN)
    add_test(NAME window_shares_vulkan
             COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe}
                     -DCHECK=$<TARGET_FILE:check_bmp> -DSHOT=${CMAKE_CURRENT_BINARY_DIR}/shared_vulkan.bmp
                     -DRENDERER=vulkan -DDRIVER=offscreen -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/window_shared.cmake)
    set_tests_properties(window_shares_vulkan PROPERTIES SKIP_REGULAR_EXPRESSION "no shared window here: skipped")
  endif()
  if(NATIVETM_D3D12)
    add_test(NAME window_shares_dx12
             COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe}
                     -DCHECK=$<TARGET_FILE:check_bmp> -DSHOT=${CMAKE_CURRENT_BINARY_DIR}/shared_dx12.bmp
                     -DRENDERER=dx12 -DDRIVER= -DREQUIRE=NATIVETM_REQUIRE_D3D12
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/window_shared.cmake)
    set_tests_properties(window_shares_dx12 PROPERTIES SKIP_REGULAR_EXPRESSION "no shared window here: skipped")
  endif()
  add_test(NAME window_frame_limit
           COMMAND ${CMAKE_COMMAND} -DLAUNCHER=$<TARGET_FILE:display_test> -DEXE=${display_exe}
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/window_pacing.cmake)
  set_tests_properties(window_frame_limit PROPERTIES SKIP_REGULAR_EXPRESSION "cannot open a window: skipped")
endif()
add_test(NAME launcher_rejects_bad_filter COMMAND display_test --filter smooth ${display_exe})
set_tests_properties(launcher_rejects_bad_filter PROPERTIES WILL_FAIL TRUE)

# The GTE (3D maths chip).
foreach(t regs rtp colour precise)
  add_executable(test_gte_${t} gte/test_gte_${t}.cpp)
  target_link_libraries(test_gte_${t} PRIVATE nativetm_gte)
  add_test(NAME gte_${t} COMMAND test_gte_${t})
endforeach()

# A plugin built the way the player builds a game's code, loaded by the host.
add_library(test_fake_game_plugin MODULE plugin/fake_game.c ${PROJECT_SOURCE_DIR}/src/plugin/plugin_stub.c)
target_include_directories(test_fake_game_plugin PRIVATE ${PROJECT_SOURCE_DIR}/src/runtime ${PROJECT_SOURCE_DIR}/src/gte ${PROJECT_SOURCE_DIR}/src/plugin)
target_compile_definitions(test_fake_game_plugin PRIVATE NATIVETM_PLUGIN=1)
set_target_properties(test_fake_game_plugin PROPERTIES C_VISIBILITY_PRESET hidden)
add_executable(test_plugin plugin/test_plugin.cpp)
target_link_libraries(test_plugin PRIVATE nativetm_plugin_host)
add_dependencies(test_plugin test_fake_game_plugin)
add_test(NAME plugin COMMAND test_plugin $<TARGET_FILE:test_fake_game_plugin>)
add_test(NAME compatibility_list COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_compatibility.py ${PROJECT_SOURCE_DIR})
add_test(NAME plugin_api COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/plugin/check_api.py ${PROJECT_SOURCE_DIR})

# The one-click player, end to end on a synthetic disc image: recognise the
# disc, recompile its program, compile it into a plugin with a real C compiler,
# load it and run it. Needs a compiler for game plugins (Zig, as in releases):
# set NATIVETM_PLUGIN_CC when configuring. CI does.
set(NATIVETM_PLUGIN_CC "$ENV{NATIVETM_PLUGIN_CC}" CACHE FILEPATH "C compiler (or zig) for the player tests")
if(NATIVETM_WINDOW AND NATIVETM_PLUGIN_CC)
  set(player_image ${CMAKE_CURRENT_BINARY_DIR}/player_image)
  set(player_data ${CMAKE_CURRENT_BINARY_DIR}/player_data)
  add_custom_command(
    OUTPUT ${player_image}/test.cue ${player_image}/test.bin
    COMMAND make_test_disc ${player_image} ${display_exe}
    DEPENDS make_test_disc ${display_exe})
  add_custom_target(player_image_files ALL DEPENDS ${player_image}/test.cue)
  set(player_env "NATIVETM_CC=${NATIVETM_PLUGIN_CC}" "NATIVETM_DATA_DIR=${player_data}"
                 "NATIVETM_TEST_GAME=${CMAKE_CURRENT_SOURCE_DIR}/plugin/test_game.toml")
  add_test(NAME player_clean COMMAND ${CMAKE_COMMAND} -E remove_directory ${player_data})
  set_tests_properties(player_clean PROPERTIES FIXTURES_SETUP player_clean)
  add_test(NAME player_builds_and_runs_a_disc
           COMMAND nativetm-player --headless --renderer software --frames 2 --dump ${player_data}/frames
                   ${player_image}/test.cue)
  set_tests_properties(player_builds_and_runs_a_disc PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_clean FIXTURES_SETUP player_frames
                       PASS_REGULAR_EXPRESSION "Built .*stopped after 2 frames" TIMEOUT 900)
  add_test(NAME player_frame_shows_rectangle
           COMMAND check_bmp ${player_data}/frames/frame_0002.bmp 120 95 00FF00 100 80 00FF00 139 109 00FF00
                   99 80 000000 140 95 000000 10 10 000000)
  set_tests_properties(player_frame_shows_rectangle PROPERTIES FIXTURES_REQUIRED player_frames)
  # A second launch reuses the plugin it built.
  # The launcher's picture options reach the game with their values.
  add_test(NAME player_passes_frame_blending
           COMMAND nativetm-player --headless --renderer software --frames 1 --smoothing blend --refresh-rate 144
                   ${player_image}/test.cue)
  set_tests_properties(player_passes_frame_blending PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "frame blending: window only")
  add_test(NAME player_passes_anti_aliasing
           COMMAND nativetm-player --headless --renderer software --frames 1 --anti-aliasing on ${player_image}/test.cue)
  set_tests_properties(player_passes_anti_aliasing PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "anti-aliasing: drawn at")
  # A pack in the mods folder reaches the game by itself; --dump-textures with its folder.
  add_test(NAME player_texture_pack_folder
           COMMAND ${CMAKE_COMMAND} -DDIR=${player_data}/mods/test/textures
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/plugin/make_texture_pack.cmake)
  set_tests_properties(player_texture_pack_folder PROPERTIES FIXTURES_REQUIRED player_frames
                       FIXTURES_SETUP player_pack)
  add_test(NAME player_passes_texture_pack
           COMMAND nativetm-player --headless --renderer software --frames 1 ${player_image}/test.cue)
  set_tests_properties(player_passes_texture_pack PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED "player_frames;player_pack" PASS_REGULAR_EXPRESSION "texture pack: 1 textures")
  add_test(NAME player_passes_dump_textures
           COMMAND nativetm-player --headless --renderer software --frames 1 --dump-textures ${player_data}/dumped
                   ${player_image}/test.cue)
  set_tests_properties(player_passes_dump_textures PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "dumping textures to")
  add_test(NAME player_passes_music_and_effects
           COMMAND nativetm-player --headless --renderer software --frames 1 --music 30 --effects 70 ${player_image}/test.cue)
  set_tests_properties(player_passes_music_and_effects PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "music 30%, effects 70%")
  add_test(NAME player_passes_bindings
           COMMAND nativetm-player --headless --renderer software --frames 1 --keys "cross=44" --pad-buttons "cross=3" ${player_image}/test.cue)
  set_tests_properties(player_passes_bindings PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "controls remapped")
  add_test(NAME player_passes_deadzone
           COMMAND nativetm-player --headless --renderer software --frames 1 --deadzone 15 ${player_image}/test.cue)
  set_tests_properties(player_passes_deadzone PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "stick deadzone 15%")
  add_test(NAME player_passes_vibration
           COMMAND nativetm-player --headless --renderer software --frames 1 --vibration off ${player_image}/test.cue)
  set_tests_properties(player_passes_vibration PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "vibration off")
  add_test(NAME player_passes_volume
           COMMAND nativetm-player --headless --renderer software --frames 1 --volume 50 ${player_image}/test.cue)
  set_tests_properties(player_passes_volume PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "volume 50%")
  add_test(NAME player_passes_smooth_textures
           COMMAND nativetm-player --headless --renderer software --frames 1 --smooth-textures on ${player_image}/test.cue)
  set_tests_properties(player_passes_smooth_textures PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames PASS_REGULAR_EXPRESSION "smooth textures on")
  add_test(NAME player_reuses_its_build
           COMMAND nativetm-player --headless --renderer software --frames 1 ${player_image}/test.cue)
  set_tests_properties(player_reuses_its_build PROPERTIES ENVIRONMENT "${player_env}"
                       FIXTURES_REQUIRED player_frames FAIL_REGULAR_EXPRESSION "Recompiling"
                       PASS_REGULAR_EXPRESSION "stopped after 1 frames")
  # A disc with another release than the settings were made for still plays,
  # without anything that goes by address.
  add_test(NAME player_plays_another_release
           COMMAND nativetm-player --headless --renderer software --frames 1 ${player_image}/test.cue)
  set_tests_properties(player_plays_another_release PROPERTIES
                       ENVIRONMENT "NATIVETM_CC=${NATIVETM_PLUGIN_CC};NATIVETM_DATA_DIR=${CMAKE_CURRENT_BINARY_DIR}/player_release;NATIVETM_TEST_GAME=${CMAKE_CURRENT_SOURCE_DIR}/plugin/other_release.toml"
                       PASS_REGULAR_EXPRESSION "another release.*stopped after 1 frames" TIMEOUT 900)
  # A file mod can replace the game's program: the player converts that one.
  set(player_swap ${CMAKE_CURRENT_BINARY_DIR}/player_swap)
  add_test(NAME player_swap_setup COMMAND ${CMAKE_COMMAND} -E copy ${launcher_exe} ${player_swap}/mods/test/files/BIN/TEST.EXE)
  set_tests_properties(player_swap_setup PROPERTIES FIXTURES_SETUP player_swap)
  add_custom_target(player_swap_folder ALL COMMAND ${CMAKE_COMMAND} -E make_directory ${player_swap}/mods/test/files/BIN)
  add_test(NAME player_runs_a_replaced_program
           COMMAND nativetm-player --headless --renderer software --frames 2 ${player_image}/test.cue)
  set_tests_properties(player_runs_a_replaced_program PROPERTIES
                       ENVIRONMENT "NATIVETM_CC=${NATIVETM_PLUGIN_CC};NATIVETM_DATA_DIR=${player_swap};NATIVETM_TEST_GAME=${CMAKE_CURRENT_SOURCE_DIR}/plugin/test_game.toml"
                       FIXTURES_REQUIRED player_swap PASS_REGULAR_EXPRESSION "replaced BIN/TEST.EXE.*game code returned"
                       TIMEOUT 900)
  # Ranked play started from the player: each match copy must load the game.
  set(player_duel ${CMAKE_CURRENT_BINARY_DIR}/player_duel)
  add_custom_command(
    OUTPUT ${player_duel}/test.cue ${player_duel}/test.bin
    COMMAND make_test_disc ${player_duel} ${duel_exe}
    DEPENDS make_test_disc ${duel_exe})
  add_custom_target(player_duel_files ALL DEPENDS ${player_duel}/test.cue)
  set(player_duel_env "NATIVETM_CC=${NATIVETM_PLUGIN_CC}" "NATIVETM_DATA_DIR=${player_duel}/data"
                      "NATIVETM_TEST_GAME=${CMAKE_CURRENT_SOURCE_DIR}/plugin/duel_game.toml")
  add_test(NAME player_duel_builds
           COMMAND nativetm-player --headless --renderer software --frames 1 ${player_duel}/test.cue)
  set_tests_properties(player_duel_builds PROPERTIES ENVIRONMENT "${player_duel_env}" TIMEOUT 900
                       FIXTURES_SETUP player_duel PASS_REGULAR_EXPRESSION "stopped after 1 frames")
  if(Python3_FOUND)
    add_test(NAME server_ranked_through_the_player
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/ranked.py four_after_wait
                     $<TARGET_FILE:nativetm-server> $<TARGET_FILE:nativetm-player> ${player_duel}/test.cue)
    set_tests_properties(server_ranked_through_the_player PROPERTIES ENVIRONMENT "${player_duel_env}"
                         FIXTURES_REQUIRED player_duel TIMEOUT 400 RUN_SERIAL TRUE)
  endif()
  # Online commands that need no game run without a disc.
  add_test(NAME player_online_without_a_game COMMAND nativetm-player --headless --leaderboard level)
  set_tests_properties(player_online_without_a_game PROPERTIES ENVIRONMENT "${player_env}"
                       PASS_REGULAR_EXPRESSION "has no NativeTM server set up" TIMEOUT 60)
  # A program that unpacks code into RAM and calls it: the first run captures
  # the code, the player recompiles it and starts again, and the program's
  # own checks pass on the second run.
  set(unpack_exe ${CMAKE_CURRENT_BINARY_DIR}/e2e/unpack.exe)
  set(unpack_image ${CMAKE_CURRENT_BINARY_DIR}/unpack_image)
  add_custom_command(
    OUTPUT ${unpack_exe}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/e2e
    COMMAND make_test_exes unpack ${unpack_exe}
    DEPENDS make_test_exes)
  add_custom_command(
    OUTPUT ${unpack_image}/test.cue ${unpack_image}/test.bin
    COMMAND make_test_disc ${unpack_image} ${unpack_exe}
    DEPENDS make_test_disc ${unpack_exe})
  add_custom_target(unpack_image_files ALL DEPENDS ${unpack_image}/test.cue)
  set(unpack_env "NATIVETM_CC=${NATIVETM_PLUGIN_CC}" "NATIVETM_DATA_DIR=${CMAKE_CURRENT_BINARY_DIR}/player_unpack_data"
                 "NATIVETM_TEST_GAME=${CMAKE_CURRENT_SOURCE_DIR}/plugin/test_game.toml")
  add_test(NAME player_unpack_clean COMMAND ${CMAKE_COMMAND} -E remove_directory ${CMAKE_CURRENT_BINARY_DIR}/player_unpack_data)
  set_tests_properties(player_unpack_clean PROPERTIES FIXTURES_SETUP player_unpack_clean)
  add_test(NAME player_recompiles_unpacked_code
           COMMAND nativetm-player --headless --renderer software ${unpack_image}/test.cue)
  set_tests_properties(player_recompiles_unpacked_code PROPERTIES ENVIRONMENT "${unpack_env}"
                       FIXTURES_REQUIRED player_unpack_clean TIMEOUT 900
                       PASS_REGULAR_EXPRESSION "captured new game code at 80110000.*1 in 1 unpacked code blocks.*game code returned \\(v0 = 00000000\\)")
  add_executable(test_build_game plugin/test_build_game.cpp ${PROJECT_SOURCE_DIR}/tools/player/build_game.cpp)
  target_include_directories(test_build_game PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/tools/player)
  target_link_libraries(test_build_game PRIVATE nativetm_recomp_lib nativetm_plugin_host SDL3::SDL3-static)
  add_dependencies(test_build_game nativetm-player)  # it fills the sdk folder
  add_test(NAME player_build_game COMMAND test_build_game ${NATIVETM_PLUGIN_CC} $<TARGET_FILE_DIR:nativetm-player>/sdk)
  set_tests_properties(player_build_game PROPERTIES TIMEOUT 900)
  add_test(NAME player_self_test COMMAND nativetm-player --self-test)
  set_tests_properties(player_self_test PROPERTIES ENVIRONMENT "${player_env}" PASS_REGULAR_EXPRESSION "self-test passed")
endif()

# Started without a disc, the player opens its menu.
if(TARGET nativetm-player)
  add_test(NAME player_opens_the_menu COMMAND nativetm-player)
  set_tests_properties(player_opens_the_menu PROPERTIES
                       ENVIRONMENT "SDL_VIDEODRIVER=offscreen;NATIVETM_MENU_FRAMES=30;NATIVETM_DATA_DIR=${CMAKE_CURRENT_BINARY_DIR}/player_menu_data"
                       PASS_REGULAR_EXPRESSION "the menu drew 30 frames" TIMEOUT 120)
  if(WIN32 AND Python3_FOUND)
    add_test(NAME player_hides_its_console
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/hidden_console.py
                     $<TARGET_FILE:nativetm-player> ${CMAKE_CURRENT_BINARY_DIR}/player_hidden_data)
  endif()
  # macOS's CI machines cannot open SDL's offscreen window, as above.
  if(APPLE)
    set_tests_properties(player_opens_the_menu PROPERTIES SKIP_REGULAR_EXPRESSION "the menu cannot open a window")
  endif()
endif()

# The XMB menu shown when NativeTM starts without a disc: menus, settings and
# drawing, all without a window.
add_executable(test_ingame_menu ingame/test_ingame_menu.cpp)
target_link_libraries(test_ingame_menu PRIVATE nativetm_ingame)
add_test(NAME ingame_menu COMMAND test_ingame_menu)
add_executable(nativetm-ingame-snapshot ingame/ingame_snapshot.cpp)
target_link_libraries(nativetm-ingame-snapshot PRIVATE nativetm_ingame)
add_test(NAME ingame_menu_draws_pages COMMAND nativetm-ingame-snapshot ${CMAKE_CURRENT_BINARY_DIR})
set_tests_properties(ingame_menu_draws_pages PROPERTIES PASS_REGULAR_EXPRESSION "wrote 7 pages")

add_executable(test_launcher launcher/test_launcher.cpp)
target_link_libraries(test_launcher PRIVATE nativetm_launcher nativetm_vehicles)
add_test(NAME xmb_menu COMMAND test_launcher)
add_executable(test_online_data launcher/test_online_data.cpp)
target_link_libraries(test_online_data PRIVATE nativetm_launcher)
add_test(NAME launcher_online_data COMMAND test_online_data)
add_executable(test_update launcher/test_update.cpp)
target_link_libraries(test_update PRIVATE nativetm_launcher)
add_test(NAME launcher_updater COMMAND test_update)
add_executable(nativetm-launcher-snapshot launcher/snapshot.cpp)
target_link_libraries(nativetm-launcher-snapshot PRIVATE nativetm_launcher nativetm_vehicles)
add_test(NAME xmb_menu_draws_frames
         COMMAND nativetm-launcher-snapshot ${CMAKE_CURRENT_BINARY_DIR}/launcher_frames)
set_tests_properties(xmb_menu_draws_frames PROPERTIES PASS_REGULAR_EXPRESSION "wrote 77 frames")
# The menu is drawn on several threads: the same frames under a race checker.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  get_target_property(launcher_sources nativetm_launcher SOURCES)
  get_target_property(launcher_dir nativetm_launcher SOURCE_DIR)
  set(race_sources)
  foreach(source ${launcher_sources})
    if(NOT IS_ABSOLUTE ${source})
      set(source ${launcher_dir}/${source})
    endif()
    if(source MATCHES "/src/launcher/[a-z_]+\\.cpp$")
      list(APPEND race_sources ${source})
    endif()
  endforeach()
  add_executable(test_launcher_races launcher/snapshot.cpp ${race_sources})
  target_compile_options(test_launcher_races PRIVATE -fsanitize=thread -O1 -g)
  target_link_options(test_launcher_races PRIVATE -fsanitize=thread)
  target_include_directories(test_launcher_races PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb ${PROJECT_SOURCE_DIR}/src/util)
  # The fonts come from the library; its own copies of the rest are not used.
  target_link_libraries(test_launcher_races PRIVATE nativetm_launcher nativetm_vehicles)
  add_test(NAME xmb_menu_has_no_races
           COMMAND test_launcher_races ${CMAKE_CURRENT_BINARY_DIR}/launcher_races 640 360)
  set_tests_properties(xmb_menu_has_no_races PROPERTIES ENVIRONMENT "NATIVETM_LAUNCHER_THREADS=4"
                       SKIP_REGULAR_EXPRESSION "unexpected memory mapping")
endif()

add_executable(test_lockstep net/test_lockstep.cpp)
target_link_libraries(test_lockstep PRIVATE nativetm_net)
add_test(NAME net_lockstep COMMAND test_lockstep)

add_executable(test_meet net/test_meet.cpp)
target_link_libraries(test_meet PRIVATE nativetm_net)
add_test(NAME net_meet COMMAND test_meet)

add_executable(test_udp net/test_udp.cpp)
target_link_libraries(test_udp PRIVATE nativetm_net)
add_test(NAME net_udp COMMAND test_udp)

add_executable(test_online_wire online/test_wire.cpp)
target_link_libraries(test_online_wire PRIVATE nativetm_online)
add_test(NAME online_wire COMMAND test_online_wire)
add_executable(test_online_session online/test_session.cpp)
target_link_libraries(test_online_session PRIVATE nativetm_online)
add_test(NAME online_session COMMAND test_online_session)
add_executable(test_online_request online/test_request.cpp)
target_link_libraries(test_online_request PRIVATE nativetm_online)
add_test(NAME online_request COMMAND test_online_request)

add_executable(test_server_rank server/test_rank.cpp)
target_link_libraries(test_server_rank PRIVATE nativetm_server_core)
add_test(NAME server_rank COMMAND test_server_rank)
add_executable(test_server_lobby server/test_lobby.cpp)
target_link_libraries(test_server_lobby PRIVATE nativetm_server_core)
add_test(NAME server_lobby COMMAND test_server_lobby)
add_executable(test_server_unlocks server/test_unlocks.cpp)
target_link_libraries(test_server_unlocks PRIVATE nativetm_server_core)
add_test(NAME server_unlocks COMMAND test_server_unlocks)
add_executable(test_server_store server/test_store.cpp)
target_link_libraries(test_server_store PRIVATE nativetm_server_core)
add_test(NAME server_store COMMAND test_server_store)
add_executable(test_server_social server/test_social.cpp)
target_link_libraries(test_server_social PRIVATE nativetm_server_core)
add_test(NAME server_social COMMAND test_server_social)
add_executable(test_pictures pictures/test_pictures.cpp)
target_link_libraries(test_pictures PRIVATE nativetm_pictures)
target_compile_definitions(test_pictures PRIVATE NATIVETM_TEST_PICTURES="${CMAKE_CURRENT_SOURCE_DIR}/pictures/files")
add_test(NAME pictures COMMAND test_pictures)
add_executable(online_probe server/probe.cpp)
target_link_libraries(online_probe PRIVATE nativetm_online)
if(Python3_FOUND)
  add_test(NAME server_hello
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/hello.py
                   $<TARGET_FILE:nativetm-server> $<TARGET_FILE:online_probe>)
endif()
if(Python3_FOUND)
  add_test(NAME server_connect
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/connect.py
                   $<TARGET_FILE:nativetm-server> $<TARGET_FILE:launcher_spin>)
  set_tests_properties(server_connect PROPERTIES TIMEOUT 120)
  add_test(NAME server_signin
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/signin.py
                   $<TARGET_FILE:nativetm-server> $<TARGET_FILE:launcher_spin>)
  add_test(NAME server_accounts
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/accounts.py
                   $<TARGET_FILE:nativetm-server> $<TARGET_FILE:launcher_spin>)
  set_tests_properties(server_accounts PROPERTIES TIMEOUT 120)
  add_test(NAME server_oneclick
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/oneclick.py
                   $<TARGET_FILE:nativetm-server> $<TARGET_FILE:launcher_spin>)
  set_tests_properties(server_oneclick PROPERTIES TIMEOUT 180)
endif()
if(Python3_FOUND)
  # Ranked lobbies with the duel test program (built above, with a result reader).
  foreach(mode eight four_after_wait forfeit disagree long_wait restart)
    add_test(NAME server_ranked_${mode}
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/ranked.py ${mode}
                     $<TARGET_FILE:nativetm-server> $<TARGET_FILE:launcher_duel> ${duel_exe})
    set_tests_properties(server_ranked_${mode} PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
  endforeach()
endif()
if(Python3_FOUND AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
  add_test(NAME server_setup_linux
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/setup_linux.py ${PROJECT_SOURCE_DIR}/tools/server/setup-linux.sh)
endif()
add_executable(people_agent server/agent_main.cpp)
target_link_libraries(people_agent PRIVATE nativetm_people)
if(Python3_FOUND)
  foreach(mode people pictures lossy_pictures)
    add_test(NAME server_${mode}
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/people.py ${mode}
                     $<TARGET_FILE:nativetm-server> $<TARGET_FILE:launcher_spin> $<TARGET_FILE:people_agent>)
    set_tests_properties(server_${mode} PROPERTIES TIMEOUT 120)
  endforeach()
  add_test(NAME server_friendly
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/people.py friendly
                   $<TARGET_FILE:nativetm-server> $<TARGET_FILE:launcher_duel> $<TARGET_FILE:people_agent> ${duel_exe})
  set_tests_properties(server_friendly PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
endif()
if(Python3_FOUND)
  add_test(NAME server_boards
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/server/boards.py
                   $<TARGET_FILE:nativetm-server> $<TARGET_FILE:launcher_spin>)
endif()

if(Python3_FOUND)
  # Signing in uses one fixed port on this PC, so these take turns.
  set_tests_properties(server_signin server_boards server_connect server_people server_pictures server_lossy_pictures
                       PROPERTIES RESOURCE_LOCK sign_in_port)
endif()

# Vehicle models and their preview, on a made-up car.
add_executable(test_vehicles vehicles/test_vehicles.cpp)
target_link_libraries(test_vehicles PRIVATE nativetm_vehicles)
add_test(NAME vehicles COMMAND test_vehicles)
