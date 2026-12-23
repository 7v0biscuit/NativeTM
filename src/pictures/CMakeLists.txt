# Profile pictures: reading PNG, JPG and GIF files other players made.
add_library(nativetm_pictures STATIC picture.cpp)
target_compile_features(nativetm_pictures PUBLIC cxx_std_17)
target_include_directories(nativetm_pictures PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
                           PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
