# Vehicles: readers for each game's models, and the preview drawing.
add_library(nativetm_vehicles STATIC dmd.cpp preview.cpp garage.cpp car.cpp mr.cpp psxcar.cpp psxcar_write.cpp sounds.cpp engine.cpp shown.cpp share.cpp port.cpp painted.cpp imported.cpp)
target_include_directories(nativetm_vehicles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(nativetm_vehicles PRIVATE ${PROJECT_SOURCE_DIR}/src/util)
