# Vehicles: readers for each game's models, and the preview drawing.
add_library(nativetm_vehicles STATIC dmd.cpp preview.cpp garage.cpp car.cpp mr.cpp psxcar.cpp psxcar_write.cpp sounds.cpp engine.cpp shown.cpp share.cpp port.cpp painted.cpp imported.cpp online.cpp)
# Two PCs build the same vehicles for an online match, so every compiler has to
# give the same bytes: no multiply-and-add in one step, which rounds once
# where the separate steps round twice.
if(NOT MSVC)
  target_compile_options(nativetm_vehicles PRIVATE -ffp-contract=off)
endif()
target_include_directories(nativetm_vehicles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(nativetm_vehicles PRIVATE ${PROJECT_SOURCE_DIR}/src/util)
