add_library(nativetm_net STATIC lockstep.c)
target_include_directories(nativetm_net PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
