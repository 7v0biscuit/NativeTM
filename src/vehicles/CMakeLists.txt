# Vehicles: readers for each game's models, and the preview drawing.
add_library(nativetm_vehicles STATIC dmd.cpp preview.cpp garage.cpp)
target_include_directories(nativetm_vehicles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
