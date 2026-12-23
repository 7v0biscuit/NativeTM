# The menu's open line to the server: friends, messages, pictures, invites.
add_library(nativetm_people STATIC agent.cpp)
target_compile_features(nativetm_people PUBLIC cxx_std_17)
target_include_directories(nativetm_people PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
find_package(Threads REQUIRED)
target_link_libraries(nativetm_people PUBLIC nativetm_online nativetm_pictures Threads::Threads)
