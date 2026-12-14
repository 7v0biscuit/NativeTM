add_library(nativetm_gte STATIC gte.c gte_ops.c)
target_include_directories(nativetm_gte PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
